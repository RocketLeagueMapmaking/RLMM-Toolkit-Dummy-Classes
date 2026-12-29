#include "World.hpp"

#include "Text.hpp"

#include <algorithm>

namespace dummygen {

namespace {

constexpr std::uint32_t STRUCT_IMMUTABLE = 0x20;
constexpr std::uint32_t STRUCT_IMMUTABLE_WHEN_COOKED = 0x80;

// Far more than real packages have. Damaged ones could keep the reader busy forever otherwise
const int MAX_DEPTH = 32;
const int MAX_VALUES = 5000000;

}

World::World(std::vector<std::unique_ptr<Package>> packages) :
    mPackages(std::move(packages))
{
    for (const std::unique_ptr<Package>& package : mPackages) {
        mPackagesByTitle[lower(package->title())] = package.get();
        for (Object& object : package->exports()) {
            mObjects.emplace(object.key, &object);
            if (object.className == "ScriptStruct") {
                mStructsByName.emplace(object.name, &object);
            }
            if (object.outerIndex != 0) {
                mInside[object.outer()].push_back(&object);
            }
        }
    }
}

void World::ignore(const std::unordered_set<std::string>& classes) {
    for (const std::unique_ptr<Package>& package : mPackages) {
        for (std::vector<Object>* table : { &package->exports(), &package->imports() }) {
            for (Object& object : *table) {
                // The class is the second part of the path, and Default__ and its name for its default values
                const std::size_t start = object.key.find('.');
                if (start == std::string::npos) {
                    continue;
                }
                std::string name = firstPart(std::string_view(object.key).substr(start + 1));
                if (startsWith(name, "default__")) {
                    name.erase(0, 9);
                }
                if (classes.count(object.key.substr(0, start + 1) + name) > 0) {
                    object.ignored = true;
                    if (!object.isImport()) {
                        mObjects.erase(object.key);
                    }
                }
            }
        }
    }
}

bool World::owns(const Package* package) const {
    return std::any_of(mPackages.begin(), mPackages.end(), [package](const auto& own) { return own.get() == package; });
}

// ---------- fields ----------

Object* World::find(const std::string& key) const {
    const auto found = mObjects.find(key);
    return found == mObjects.end() ? nullptr : found->second;
}

Object* World::resolve(Object* object) const {
    if (!object || !object->isImport()) {
        return object;
    }
    Object* found = find(object->key);
    return found || !mFallback ? found : mFallback->find(object->key);
}

Field* World::field(Object* object) {
    object = resolve(object);
    if (!object || !isField(*object)) {
        return nullptr;
    }
    const auto found = mFields.find(object);
    if (found != mFields.end()) {
        return found->second;
    }
    try {
        mDecoded.push_back(decode(object));
        remember(mDecoded.back().get());
    }
    catch (const PackageError& e) {
        mFields[object] = nullptr;
        mErrors[object->path] = e.what();
    }
    return mFields[object];
}

void World::remember(Field* field) {
    mFields[field->object] = field;
    if (isStruct(field)) {
        for (const std::unique_ptr<Field>& child : static_cast<Struct*>(field)->children) {
            remember(child.get());
        }
    }
}

std::vector<Class*> World::classes(Package& package) {
    std::vector<Class*> found;
    for (Object& object : package.exports()) {
        if (object.className == "Class") {
            if (Class* c = fieldAs<Class>(&object)) {
                found.push_back(c);
            }
        }
    }
    return found;
}

Class* World::classNamed(const std::string& name) {
    if (mClassesByName.empty()) {
        for (const std::unique_ptr<Package>& package : mPackages) {
            for (Class* c : classes(*package)) {
                mClassesByName.emplace(lower(c->name()), c);
            }
        }
    }
    const auto found = mClassesByName.find(lower(name));
    return found == mClassesByName.end() ? nullptr : found->second;
}

std::vector<Struct*> World::chain(Struct* s) {
    std::vector<Struct*> found;
    while (s && std::find(found.begin(), found.end(), s) == found.end()) {
        found.push_back(s);
        s = fieldAs<Struct>(s->super);
    }
    return found;
}

bool World::isA(Struct* s, const std::string& name) {
    const std::vector<Struct*> parents = chain(s);
    return std::any_of(parents.begin(), parents.end(), [&name](const Struct* parent) { return parent->name() == name; });
}

Property* World::member(Struct* s, const std::string& name) {
    const std::string key = lower(name);
    for (Struct* parent : chain(s)) {
        auto found = mMembers.find(parent);
        if (found == mMembers.end()) {
            found = mMembers.emplace(parent, std::unordered_map<std::string, Property*>{}).first;
            for (Property* property : parent->all<Property>()) {
                found->second[lower(property->name())] = property;
            }
        }
        const auto property = found->second.find(key);
        if (property != found->second.end()) {
            return property->second;
        }
    }
    return nullptr;
}

Struct* World::structNamed(const std::string& name) {
    const auto found = mStructsByName.find(name);
    return found == mStructsByName.end() ? nullptr : fieldAs<Struct>(found->second);
}

void World::addCommentsTo(Comments& comments) {
    for (const std::unique_ptr<Package>& package : mPackages) {
        for (const Object& object : package->exports()) {
            if (object.className != "MetaData") {
                continue;
            }
            Reader reader = object.reader();
            reader.readI32();
            reader.readName();
            for (std::int32_t i = reader.readCount(8); i > 0; --i) {
                const Object* of = reader.readObject();
                Tags tags;
                for (std::int32_t k = reader.readCount(12); k > 0; --k) {
                    std::string name = reader.readName();
                    std::string text = reader.readText();
                    if (name != "OrderIndex") {
                        tags.emplace_back(std::move(name), std::move(text));
                    }
                }
                if (of && !tags.empty()) {
                    comments[of->key] = std::move(tags);
                }
            }
        }
    }
}

const std::vector<Object*>& World::inside(Object* object) {
    static const std::vector<Object*> nothing;
    // Default objects of another world can be asked for as well. Their packages are not in the table
    if (!owns(object->package)) {
        return mFallback && mFallback->owns(object->package) ? mFallback->inside(object) : nothing;
    }
    const auto found = mInside.find(object);
    return found == mInside.end() ? nothing : found->second;
}

// ---------- default values ----------

const Values& World::defaults(Object* object) {
    const auto found = mDefaults.find(object);
    if (found != mDefaults.end()) {
        return found->second;
    }
    Values values;
    try {
        values = readDefaults(object);
    }
    catch (const PackageError& e) {
        mErrors[object->path] = "default values of " + object->className + " (" + std::to_string(object->size) + " bytes): " + e.what();
    }
    return mDefaults[object] = std::move(values);
}

const Values& World::classDefaults(Class* c) {
    const auto found = mInheritedDefaults.find(c);
    if (found != mInheritedDefaults.end()) {
        return found->second;
    }
    mInheritedDefaults[c];    // In case the class is based on itself
    Values values;
    if (Class* parent = fieldAs<Class>(c->super)) {
        values = classDefaults(parent);
    }
    if (Object* object = resolve(c->defaultObject)) {
        values.setAll(defaults(object));
    }
    return mInheritedDefaults[c] = std::move(values);
}

const Values& World::structDefaults(Struct* s) {
    const auto found = mInheritedDefaults.find(s);
    if (found != mInheritedDefaults.end()) {
        return found->second;
    }
    mInheritedDefaults[s];
    Values values;
    if (Struct* parent = fieldAs<Struct>(s->super)) {
        values = structDefaults(parent);
    }
    try {
        mValueCount = 0;
        Reader reader(*s->object->package, s->defaultsStart, s->defaultsEnd);
        values.setAll(readTagged(reader, s, 0));
    }
    catch (const PackageError& e) {
        mErrors[s->object->path] = std::string("default values: ") + e.what();
    }
    return mInheritedDefaults[s] = std::move(values);
}

Values World::readDefaults(Object* object) {
    mValueCount = 0;
    Reader reader = object->reader();
    Struct* type = fieldAs<Struct>(object->classObject());
    const bool isClassDefault = (object->flags & OBJECT_CLASS_DEFAULT) != 0;
    if ((object->className == "DominantDirectionalLightComponent" || object->className == "DominantSpotLightComponent") && !isClassDefault) {
        reader.skip(2 * std::int64_t(reader.readCount(2)));    // Their shadow map
    }
    if (object->flags & OBJECT_HAS_STACK) {
        const std::int32_t node = reader.readI32();
        reader.skip(4 + 4 + 2);
        if (reader.readCount() != 0) {
            throw PackageError(object->path + " has a saved state stack");
        }
        if (node != 0) {
            reader.readI32();
        }
    }

    const std::vector<Struct*> parents = chain(type);
    const Object* top = parents.empty() ? object->classObject() : parents.back()->super;    // Only if its package is missing
    const bool isComponent = isA(type, "Component") || (top && endsWith(top->name, "Component"));
    if (isComponent && !isClassDefault) {
        reader.readI32();    // The class that has the template
        if (object->isInDefault()) {
            reader.readName();
        }
    }
    reader.readI32();    // Net index
    return readTagged(reader, type, 0);
}

Values World::readTagged(Reader& reader, Struct* s, int depth) {
    if (depth > MAX_DEPTH) {
        throw PackageError("a value contains itself");
    }
    Values values;
    for (std::string name = reader.readName(); name != "None"; name = reader.readName()) {
        const std::string kind = reader.readName();
        const std::int32_t size = reader.readI32();
        const std::int32_t index = reader.readI32();
        const Type type = typeOf(kind);
        // The name of the struct or enum
        const std::string tag = type == Type::Struct || type == Type::Byte ? reader.readName() : std::string();
        if (type == Type::Bool) {
            values.set(name, index, Value::ofBool(reader.readU8() != 0));
            continue;
        }
        const std::size_t start = reader.position();
        reader.skip(size);
        Reader inner(reader.package(), start, reader.position());
        Value value = readValue(inner, member(s, name), type, true, tag, depth);
        if (inner.remaining() > 0 && !value.is(Value::Kind::Unknown)) {
            throw PackageError(name + ": " + std::to_string(inner.remaining()) + " bytes left over");
        }
        values.set(name, index, std::move(value));
    }
    return values;
}

// Tagged values come with their type and size, the others are packed.
Value World::readValue(Reader& reader, const Property* property, Type type, bool isTagged, const std::string& tag, int depth) {
    if (++mValueCount > MAX_VALUES) {
        throw PackageError("too many values");
    }
    if (property && property->type != type) {
        property = nullptr;    // It had another type when it was saved
    }
    switch (type) {
    case Type::Bool:
        return Value::ofBool(reader.readU8() != 0);
    case Type::Int:
        return Value::ofInt(reader.readI32());
    case Type::QWord:
        return Value::ofQWord(reader.readU64());
    case Type::Float:
        return Value::ofFloat(reader.readFloat());
    case Type::String:
        return Value::ofText(Value::Kind::Text, reader.readText());
    case Type::Name:
        return Value::ofText(Value::Kind::Name, reader.readName());
    case Type::Byte: {
        const bool isName = isTagged ? reader.remaining() == 8 : property && property->reference;
        return isName ? Value::ofText(Value::Kind::Enum, reader.readName()) : Value::ofInt(reader.readU8());
    }
    case Type::Delegate: {
        Values callback;
        callback.set("Object", 0, Value::ofObject(reader.readObject()));
        callback.set("Function", 0, Value::ofText(Value::Kind::Name, reader.readName()));
        return Value::ofStruct(std::move(callback));
    }
    case Type::Struct:
        return readStruct(reader, property, isTagged, tag, depth + 1);
    case Type::Array:
        return readArray(reader, property, depth + 1);
    case Type::Object:
    case Type::Component:
    case Type::Class:
    case Type::Interface:
        return Value::ofObject(reader.readObject());
    default:
        throw PackageError("a value of an unknown type");
    }
}

Value World::readStruct(Reader& reader, const Property* property, bool isTagged, const std::string& tag, int depth) {
    if (depth > MAX_DEPTH) {
        throw PackageError("a value contains itself");
    }
    Struct* s = property ? fieldAs<Struct>(property->reference) : structNamed(tag);
    if (!s) {
        if (isTagged) {
            return Value::ofStruct(readTagged(reader, nullptr, depth));
        }
        const std::string name = property && property->reference ? property->reference->name : tag;
        return Value::ofText(Value::Kind::Unknown, "struct " + name + " isn't in the packages");
    }

    const std::uint32_t packedFlags = STRUCT_IMMUTABLE | (reader.package().isCooked() ? STRUCT_IMMUTABLE_WHEN_COOKED : 0);
    const std::vector<Struct*> parents = chain(s);
    if (std::none_of(parents.begin(), parents.end(), [packedFlags](const Struct* parent) { return (parent->flags & packedFlags) != 0; })) {
        return Value::ofStruct(readTagged(reader, s, depth));
    }
    // The struct's own variables come before those of what it is based on: a Plane starts with W
    Values values;
    for (const Struct* parent : parents) {
        for (const Property* member : parent->all<Property>()) {
            for (int i = 0; i < member->size; ++i) {
                values.set(member->name(), i, readValue(reader, member, member->type, false, {}, depth));
            }
        }
    }
    return Value::ofStruct(std::move(values));
}

Value World::readArray(Reader& reader, const Property* property, int depth) {
    const std::int32_t count = reader.readCount();
    if (count == 0) {
        return Value::ofList({});
    }
    if (!property || !property->inner) {
        return Value::ofText(Value::Kind::Unknown, "the array's declaration isn't in the packages");
    }
    const Property& inner = *property->inner;
    std::vector<Value> list;
    // Bytes with an enum are stored as names or as numbers. The size tells which
    const bool isNames = inner.type == Type::Byte && reader.remaining() == 8 * std::size_t(count);
    for (std::int32_t i = 0; i < count; ++i) {
        if (inner.type == Type::Byte) {
            list.push_back(isNames ? Value::ofText(Value::Kind::Enum, reader.readName()) : Value::ofInt(reader.readU8()));
        }
        else {
            list.push_back(readValue(reader, &inner, inner.type, false, {}, depth));
        }
    }
    return Value::ofList(std::move(list));
}

}
