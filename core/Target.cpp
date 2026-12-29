#include "Target.hpp"

#include "Text.hpp"

#include <algorithm>
#include <functional>

namespace dummygen {

namespace {

std::string kindAndName(const std::string& kind, const std::string& name) {
    return kind + " " + lower(name);
}

template <typename T>
bool contains(const std::vector<T>& list, const T& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

bool isType(const Object& object) {
    return object.className == "Enum" || object.className == "ScriptStruct";
}

bool isInClass(const Object* object) {
    const Object* outer = object->outer();
    return outer && outer->className == "Class";
}

}

Target::Target(World& game, World& udk, const std::unordered_set<std::string>& dropped) :
    mGame(game),
    mUdk(udk)
{
    for (const std::unique_ptr<Package>& package : udk.packages()) {
        for (Object& object : package->imports()) {
            if (object.className == "Package" && object.outerIndex == 0) {
                mUdkAssets.insert(object.key);
            }
            if (object.className == "Class" && !object.ignored) {
                mUdkIntrinsic.insert(object.key);
            }
        }
        for (Object& object : package->exports()) {
            if ((object.className == "Class" || isType(object)) && !object.ignored) {
                mUdkNames[kindAndName(object.className, object.name)] = &object;
            }
        }
    }

    collect(dropped);
    for (const auto& [key, c] : mWritten) {
        if (dropped.count(lower(c->name())) > 0) {
            mKeptParents.push_back(c->name());
        }
    }
    for (const auto& [key, c] : mFiltered) {
        mFilteredNames.insert(lower(c->name()));
    }
    if (!dropped.empty()) {
        removeEmptyStructs();
    }
    mUntangled = untangle();
}

// Finds the classes to write, and everything that they need.
void Target::collect(const std::unordered_set<std::string>& dropped) {
    std::vector<Class*> todo;
    std::vector<Class*> others;    // In packages that UDK has as well
    for (const std::unique_ptr<Package>& package : mGame.packages()) {
        const bool isOwn = !mUdk.hasPackage(lower(package->title()));
        for (Class* c : mGame.classes(*package)) {
            const bool isInUdk = mUdkNames.count(kindAndName("Class", c->name())) > 0;
            if (isOwn && isInUdk) {
                mElsewhere.push_back(c->object->path);
            }
            else if (!isInUdk && !isMadeByCompiler(c->name())) {
                (isOwn ? todo : others).push_back(c);
            }
        }
    }

    if (!dropped.empty()) {
        std::vector<Class*> all = todo;
        all.insert(all.end(), others.begin(), others.end());
        std::unordered_set<std::string> parents;
        for (Class* c : all) {
            if (dropped.count(lower(c->name())) == 0) {
                for (const Struct* parent : mGame.chain(c)) {
                    if (parent != c) {
                        parents.insert(parent->object->key);
                    }
                }
            }
        }
        for (Class* c : all) {
            if (dropped.count(lower(c->name())) > 0 && parents.count(c->object->key) == 0) {
                mFiltered[c->object->key] = c;
            }
        }
        todo.erase(std::remove_if(todo.begin(), todo.end(), [this](const Class* c) { return mFiltered.contains(c->object->key); }), todo.end());
    }

    while (!todo.empty()) {
        Class* c = todo.back();
        todo.pop_back();
        if (mWritten.contains(c->object->key)) {
            continue;
        }
        mWritten[c->object->key] = c;

        // The types that only functions use do not count, because the functions can go
        std::vector<Object*> needs;
        if (c->super) {
            needs.push_back(c->super);
        }
        needs.insert(needs.end(), c->interfaces.begin(), c->interfaces.end());
        const auto addTypes = [&needs](const Struct& s) {
            for (const Property* property : s.all<Property>()) {
                const std::vector<Object*> types = typesOf(*property);
                needs.insert(needs.end(), types.begin(), types.end());
            }
            };
        addTypes(*c);
        for (const Struct* s : c->all<Struct>()) {
            if (s->super) {
                needs.push_back(s->super);
            }
            addTypes(*s);
        }
        for (Object* object : needs) {
            if (object) {
                const std::vector<Class*> found = add(object);
                todo.insert(todo.end(), found.begin(), found.end());
            }
        }
    }
}

// What UDK lacks gets written, if the game's packages have it. Returns the classes to look at next.
std::vector<Class*> Target::add(Object* object) {
    object = mGame.resolve(object);
    if (!object || has(object)) {
        return {};
    }
    const bool isClass = object->className == "Class";
    Object* home = isInClass(object) ? object->outer() : nullptr;
    if (mFiltered.contains(object->key) || (!isClass && !home)) {
        return {};
    }
    if (isClass || (!mFiltered.contains(home->key) && !mUdk.find(home->key))) {
        Class* c = as<Class>(read(isClass ? object : home));
        return c ? std::vector<Class*>{ c } : std::vector<Class*>{};
    }

    for (const auto& [key, other] : mMoved) {
        if (sameText(other->name(), object->name) && other->object->package == object->package) {
            mUnreadable[object->path] = "another class has a type with this name, and both would have to move";
            return {};
        }
    }
    Field* field = read(object);
    if (!field) {
        return {};
    }
    mMoved[object->key] = field;
    std::vector<Class*> found;
    if (isStruct(field)) {
        for (Object* type : typesOf(*static_cast<Struct*>(field))) {
            const std::vector<Class*> more = add(type);
            found.insert(found.end(), more.begin(), more.end());
        }
    }
    return found;
}

// If something cannot be read, everything that uses it becomes a comment.
Field* Target::read(Object* object) {
    if (Field* field = mGame.field(object)) {
        return field;
    }
    const std::string* error = mGame.errors().find(object->path);
    mUnreadable[object->path] = error ? *error : !object->isImport() && object->size == 0 ? "it's empty" : "it's a " + object->className;
    return nullptr;
}

// A struct that has lost all of its variables goes as well: UDK warns about it, and nobody could fill it in.
void Target::removeEmptyStructs() {
    while (true) {
        std::vector<std::string> empty;
        for (const auto& [key, field] : mMoved) {
            if (!isStruct(field) || static_cast<Struct*>(field)->super) {
                continue;
            }
            const std::vector<Property*> properties = static_cast<Struct*>(field)->all<Property>();
            if (!properties.empty() && std::none_of(properties.begin(), properties.end(), [this](const Property* p) { return isUsable(*p, {}); })) {
                empty.push_back(key);
            }
        }
        if (empty.empty()) {
            return;
        }
        for (const std::string& key : empty) {
            mFilteredNames.insert(lower((*mMoved.find(key))->name()));
            mMoved.erase(key);
        }
    }
}

std::vector<Object*> Target::typesOf(const Property& property) {
    if (property.inner) {
        return typesOf(*property.inner);
    }
    Object* type = property.type == Type::Class ? property.metaClass : property.reference;
    if (property.type == Type::Delegate && type) {
        type = type->outer();
    }
    std::vector<Object*> types;
    for (Object* object : { type, property.sizeEnum }) {
        if (object) {
            types.push_back(object);
        }
    }
    return types;
}

// With what it is based on
std::vector<Object*> Target::typesOf(const Struct& s, bool withDelegates) {
    std::vector<Object*> types;
    if (s.super) {
        types.push_back(s.super);
    }
    for (const Property* property : s.all<Property>()) {
        if (withDelegates || property->type != Type::Delegate) {
            const std::vector<Object*> more = typesOf(*property);
            types.insert(types.end(), more.begin(), more.end());
        }
    }
    return types;
}

std::vector<std::pair<std::string, std::string>> Target::orphans() const {
    std::vector<std::pair<std::string, std::string>> found;
    for (const auto& [key, c] : mWritten) {
        if (c->super && !has(c->super)) {
            found.emplace_back(c->name(), c->super->name);
        }
    }
    return found;
}

// Paths. What a parent class has is neither known in UDK nor in the game then.
std::vector<std::pair<std::string, std::string>> Target::lostParents() {
    std::vector<std::pair<std::string, std::string>> found;
    for (const auto& [key, c] : mWritten) {
        if (c->super && !field(c->super)) {
            found.emplace_back(c->object->path, c->super->path);
        }
    }
    return found;
}

// ---------- questions of the writer ----------

bool Target::isFiltered(const std::string& name) const {
    return mFilteredNames.count(lower(name)) > 0;
}

bool Target::has(const Object* object) const {
    if (mWritten.contains(object->key) || mMoved.contains(object->key) || mUdk.find(object->key) || mUdkIntrinsic.count(object->key) > 0) {
        return true;
    }
    if (mUdkNames.count(kindAndName(object->className, object->name)) > 0) {
        return true;
    }
    const Object* outer = object->outer();
    return isType(*object) && outer && mWritten.contains(outer->key);
}

// The game has added some callback types to UDK's classes, and its compiler also makes some of plain functions.
bool Target::hasDelegate(Object* object, std::vector<std::string> seen) {
    Field* field = mUdk.field(mUdk.find(object->key));
    const Object* outer = object->outer();
    if (!field && outer && mWritten.contains(outer->key)) {
        field = mGame.field(object);
        if (isStruct(field) && !contains(seen, object->key)) {
            seen.push_back(object->key);
            for (const Property* property : static_cast<Struct*>(field)->all<Property>()) {
                if ((property->flags & PROPERTY_PARAMETER) && !isUsable(*property, seen)) {
                    return false;    // It is a comment itself
                }
            }
        }
    }
    const auto* function = as<Function>(field);
    return function && (function->flags & FUNCTION_DELEGATE);
}

bool Target::isUsable(const Property& property, const std::vector<std::string>& seen) {
    if (property.inner) {
        return isUsable(*property.inner, seen);
    }
    if (property.type == Type::Delegate && property.reference && !hasDelegate(property.reference, seen)) {
        return false;
    }
    const std::vector<Object*> types = typesOf(property);
    return std::all_of(types.begin(), types.end(), [this](const Object* type) { return has(type); });
}

bool Target::hasValue(Object* enumeration, const std::string& value) {
    const auto* e = as<Enum>(field(enumeration));
    return !e || std::any_of(e->values.begin(), e->values.end(), [&value](const std::string& other) { return sameText(value, other); });
}

bool Target::hasAsset(const Object* object) const {
    return object->isImport() && mUdkAssets.count(firstPart(object->key)) > 0;
}

Field* Target::field(Object* object) {
    if (!object) {
        return nullptr;
    }
    Object* inUdk = mUdk.find(object->key);
    if (Field* found = mUdk.field(inUdk ? inUdk : elsewhereInUdk(object))) {
        return found;
    }
    return has(object) ? mGame.field(object) : nullptr;
}

Object* Target::elsewhereInUdk(const Object* object) const {
    if (!isType(*object) || mUdk.find(object->key) || mMoved.contains(object->key)) {
        return nullptr;
    }
    const Object* outer = object->outer();
    if (outer && mWritten.contains(outer->key)) {
        return nullptr;
    }
    const auto found = mUdkNames.find(kindAndName(object->className, object->name));
    return found == mUdkNames.end() ? nullptr : found->second;
}

std::vector<Struct*> Target::chain(Struct* s) {
    std::vector<Struct*> found;
    if (s) {
        Struct* known = as<Struct>(field(s->object));
        s = known ? known : s;
    }
    while (s && !contains(found, s)) {
        found.push_back(s);
        s = as<Struct>(field(s->super));
    }
    return found;
}

Property* Target::member(Struct* s, const std::string& name) {
    for (const Struct* parent : chain(s)) {
        for (Property* property : parent->all<Property>()) {
            if (sameText(property->name(), name)) {
                return property;
            }
        }
    }
    return nullptr;
}

// UDK insists on every function of an interface, and its own version can have some that the game's class
// lacks. Native interfaces are only for native classes. And UDK cannot follow what an interface of
// another package depends on.
bool Target::canImplement(Class* c, Object* interfaceClass) {
    auto* i = as<Class>(field(interfaceClass));
    if (!i || (mUdk.owns(i->object->package) && (i->object->flags & OBJECT_NATIVE))) {
        return false;
    }
    if (!sameText(i->object->package->title(), c->object->package->title()) && !dependencies(i).empty()) {
        return false;
    }
    std::unordered_set<std::string> functions;
    for (const Struct* parent : chain(c)) {
        for (const Function* function : parent->all<Function>()) {
            functions.insert(lower(function->name()));
        }
    }
    for (const Struct* parent : chain(i)) {
        for (const Function* function : parent->all<Function>()) {
            if (functions.count(lower(function->name())) == 0) {
                return false;
            }
        }
    }
    return true;
}

std::vector<Struct*> Target::ordered(const std::vector<Struct*>& structs) {
    std::vector<Struct*> out;
    std::vector<Struct*> visiting;
    const std::function<void(Struct*)> addStruct = [&](Struct* s) {
        if (contains(out, s) || contains(visiting, s)) {
            return;
        }
        visiting.push_back(s);
        for (const Object* type : typesOf(*s)) {
            Field* const* moved = mMoved.find(type->key);
            auto* other = moved ? as<Struct>(*moved) : nullptr;
            if (other && other != s && contains(structs, other)) {
                addStruct(other);
            }
        }
        out.push_back(s);
        };
    for (Struct* s : structs) {
        addStruct(s);
    }
    return out;
}

// UDK only finds the parent of a struct by itself if it is in the same class or in a parent class. The
// class is null for structs in a _Types_ class.
std::string Target::scope(const Struct* s, Class* c) {
    const Object* parent = elsewhereInUdk(s->super);
    if (!parent) {
        parent = s->super;
    }
    if (mMoved.contains(s->super->key)) {
        if (!c && firstPart(s->super->key) == firstPart(s->object->key)) {
            return {};
        }
        return typesName(firstPart(parent->path)) + ".";
    }
    const Object* home = parent->outer();
    if (!home || home->name == "Object") {
        return {};
    }
    if (c) {
        for (const Struct* other : chain(c)) {
            if (sameText(other->name(), home->name)) {
                return {};
            }
        }
    }
    return home->name + ".";
}

// UDK or the game can already have a class called _Types_<Package>.
std::string Target::typesName(const std::string& package) const {
    std::string name = "_Types_" + package;
    for (int i = 1; i < 100; ++i) {
        const std::string key = lower(package + "." + name);
        if (!mUdk.find(key) && !mWritten.contains(key)) {
            break;
        }
        name = "_Types_" + package + "_New" + (i > 1 ? std::to_string(i) : "");
    }
    return name;
}

// ---------- the order in which UDK compiles ----------

std::vector<std::vector<std::string>> Target::circles() {
    OrderedMap<std::vector<std::string>> after;
    for (const auto& [key, c] : mWritten) {
        std::vector<std::string> before;
        for (const std::string& name : dependencies(c)) {
            before.push_back(lower(name));
        }
        if (c->super && mWritten.contains(c->super->key) && firstPart(c->super->key) == firstPart(key)) {
            before.push_back(lower(c->super->name));
        }
        after[lower(c->name())] = std::move(before);
    }

    std::vector<std::vector<std::string>> found;
    std::unordered_set<std::string> done;
    std::vector<std::string> path;
    const std::function<void(const std::string&)> visit = [&](const std::string& name) {
        const auto start = std::find(path.begin(), path.end(), name);
        if (start != path.end()) {
            found.emplace_back(start, path.end());
            return;
        }
        const std::vector<std::string>* before = after.find(name);
        if (!before || done.count(name) > 0) {
            return;
        }
        path.push_back(name);
        for (const std::string& other : *before) {
            visit(other);
        }
        path.pop_back();
        done.insert(name);
        };
    for (const auto& [name, before] : after) {
        visit(name);
    }
    return found;
}

// Resolves circles by moving the enums and structs behind them to the _Types_ class of the package.
std::vector<std::string> Target::untangle() {
    std::vector<Field*> moved;
    for (const auto& [key, field] : mMoved) {
        moved.push_back(field);
    }
    for (Field* field : moved) {
        moveWithTypes(field);
    }

    std::unordered_map<std::string, Class*> classes;
    for (const auto& [key, c] : mWritten) {
        classes[lower(c->name())] = c;
    }
    std::vector<std::string> notes;
    for (int round = 0; round < 50; ++round) {
        const std::vector<std::vector<std::string>> found = circles();
        if (found.empty()) {
            break;
        }
        const std::size_t before = mMoved.size() + mLoose.size();
        for (const std::vector<std::string>& circle : found) {
            // The step around the circle that needs the fewest types
            Class* weakest = nullptr;
            std::string other;
            std::vector<Object*> types;
            for (std::size_t i = 0; i < circle.size(); ++i) {
                Class* c = classes[circle[i]];
                const std::string& next = circle[(i + 1) % circle.size()];
                const Uses used = uses(c, c->object->package->title(), {});
                const std::vector<Object*>* needed = used.find(next);
                if (needed && (!weakest || needed->size() < types.size())) {
                    weakest = c;
                    other = next;
                    types = *needed;
                }
            }
            if (!weakest) {
                continue;
            }
            const std::string pair = weakest->name() + " and " + classes[other]->name() + ": ";
            if (types.empty()) {
                notes.push_back(pair + "only callbacks");
                mLoose.emplace(lower(weakest->name()), other);
                continue;
            }
            std::vector<std::string> names;
            for (const Object* type : types) {
                names.push_back(type->name);
            }
            notes.push_back(pair + join(names, ", ") + " moved");
            for (Object* type : types) {
                if (Field* field = mGame.field(type)) {
                    mMoved[type->key] = field;
                    moveWithTypes(field);
                }
            }
        }
        if (mMoved.size() + mLoose.size() == before) {
            break;
        }
    }
    return notes;
}

// A type in a _Types_ class cannot need one that is still in a written class of the package.
void Target::moveWithTypes(Field* field) {
    if (!isStruct(field)) {
        return;
    }
    for (Object* type : typesOf(*static_cast<Struct*>(field), false)) {
        type = mGame.resolve(type);
        if (!type || type->className == "Class" || mMoved.contains(type->key) || !type->outer() || !mWritten.contains(type->outer()->key)) {
            continue;
        }
        if (firstPart(type->key) == firstPart(field->object->key)) {
            if (Field* other = mGame.field(type)) {
                mMoved[type->key] = other;
                moveWithTypes(other);
            }
        }
    }
}

std::vector<std::string> Target::dependencies(Class* c) {
    std::vector<std::string> names;
    for (const auto& [name, types] : uses(c, c->object->package->title(), {})) {
        if (mLoose.count({ lower(c->name()), name }) == 0) {
            names.push_back(mTitles[name]);
        }
    }
    return names;
}

std::vector<std::string> Target::dependenciesOfTypes(const std::string& package, const std::vector<Field*>& types) {
    const std::string own = lower(typesName(package));
    std::vector<std::string> names;
    for (const auto& [name, used] : uses(nullptr, package, types)) {
        if (name != own) {
            names.push_back(mTitles[name]);
        }
    }
    return names;
}

// The enums, structs and delegates of other classes of the package that a class uses, or that the given
// types use if there is no class.
Target::Uses Target::uses(Class* c, const std::string& package, const std::vector<Field*>& types) {
    Uses out;
    const std::string home = lower(package);
    std::unordered_set<std::string> parents;
    for (const Struct* parent : chain(c)) {
        parents.insert(parent->object->key);
    }

    const auto use = [&](Object* object, bool isDelegate) {
        if (!object) {
            return;
        }
        if (Object* inUdk = elsewhereInUdk(object)) {
            object = inUdk;
        }
        if (firstPart(object->key) != home) {
            return;
        }
        std::string name;
        if (mMoved.contains(object->key)) {
            name = typesName(firstPart(object->path));
        }
        else if (isInClass(object) && (isType(*object) || isDelegate)) {
            const Object* outer = object->outer();
            if (parents.count(outer->key) > 0 || mFiltered.contains(outer->key)) {
                return;
            }
            name = outer->name;
        }
        else {
            return;
        }
        mTitles[lower(name)] = name;
        std::vector<Object*>& used = out[lower(name)];
        if (!isDelegate && !contains(used, object)) {
            used.push_back(object);
        }
        };
    const auto useProperty = [&](const Property* property) {
        const Property* type = property;
        while (type->inner) {
            type = type->inner.get();
        }
        if (type->type == Type::Byte || type->type == Type::Struct || type->type == Type::Delegate) {
            use(type->reference, type->type == Type::Delegate);
        }
        use(type->sizeEnum, false);
        };
    const std::function<void(const Struct*)> useStruct = [&](const Struct* s) {
        for (const std::unique_ptr<Field>& child : s->children) {
            if (child->kind == FieldKind::Property) {
                useProperty(static_cast<const Property*>(child.get()));
            }
            else if (isStruct(child.get()) && child->kind != FieldKind::Class && !mMoved.contains(child->object->key)) {
                const auto* inner = static_cast<const Struct*>(child.get());
                if (child->kind == FieldKind::Struct) {
                    use(inner->super, false);
                }
                useStruct(inner);
            }
        }
        };

    if (c) {
        useStruct(c);
        return out;
    }
    for (const Field* field : types) {
        if (isStruct(field)) {
            use(static_cast<const Struct*>(field)->super, false);
            useStruct(static_cast<const Struct*>(field));
        }
    }
    return out;
}

}
