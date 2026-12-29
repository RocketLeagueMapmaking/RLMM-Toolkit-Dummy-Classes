#include "Writer.hpp"

#include "Text.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <unordered_set>

namespace dummygen {

namespace {

struct Flag {
    std::uint64_t bit;
    const char* word;
};

// In the order in which they are written. UDK should not stop anyone from reading or editing a dummy, so
// private, protected, privatewrite, protectedwrite, editconst, init and repretry are left out.
const Flag VARIABLE_FLAGS[] = {
    { 0x0000000100000000, "repnotify" },
    { 0x0000000200000000, "interp" },
    { 0x0000000400000000, "nontransactional" },
    { 0x0000000800000000, "editoronly" },
    { 0x0000001000000000, "notforconsole" },
    { 0x0000010000000000, "archetype" },
    { 0x0000020000000000, "edithide" },
    { 0x0000040000000000, "edittextbox" },
    { 0x0000100000000000, "crosslevelpassive" },
    { 0x0000200000000000, "crosslevelactive" },
    { 0x1000, "native" },
    { 0x2, "const" },
    { 0x40, "editfixedsize" },
    { 0x800000, "noexport" },
    { 0x8, "export" },
    { 0x1000000, "noimport" },
    { 0x2000000, "noclear" },
    { 0x4000000, "editinline" },
    { 0x10000000, "editinlineuse" },
    { 0x200000, "duplicatetransient" },
    { 0x40000000, "databinding" },
    { 0x80000000, "serializetext" },
    { 0x20000000, "deprecated" },
    { 0x40000, "globalconfig" },
    { 0x4000, "config" },
    { 0x8000, "localized" },
    { 0x2000, "transient" },
    { 0x4, "input" },
};

const Flag PARAMETER_FLAGS[] = {
    { 0x2, "const" },
    { 0x10, "optional" },
    { 0x100, "out" },
    { 0x800, "coerce" },
    { 0x200, "skip" },
    { 0x100000, "init" },
};

const Flag FUNCTION_FLAGS[] = {
    { 0x1, "final" },
    { 0x2000, "static" },
    { 0x100, "simulated" },
    { 0x20, "singular" },
    { 0x4, "iterator" },
    { 0x8, "latent" },
    { 0x200, "exec" },
};

constexpr std::uint32_t FUNCTION_PRIVATE = 0x40000;

const Flag STRUCT_FLAGS[] = {
    { 0x1, "native" },
    { 0x8, "transient" },
    { 0x10, "atomic" },
    { 0x20, "immutable" },
    { 0x40, "strictconfig" },
    { 0x80, "immutablewhencooked" },
    { 0x100, "atomicwhencooked" },
};

// With the word that takes back what a parent class has. noexport, nativereplication and hidedropdown are
// left out, because they are only for C++ and the editor's lists.
struct ClassFlag {
    std::uint32_t bit;
    const char* word;
    const char* opposite;
};

const ClassFlag CLASS_FLAGS[] = {
    { 0x1, "abstract", nullptr },
    { 0x8, "transient", "notransient" },
    { 0x400, "perobjectconfig", "noperobjectconfig" },
    { 0x1000, "editinlinenew", "noteditinlinenew" },
    { 0x2000, "collapsecategories", "dontcollapsecategories" },
    { 0x2000000, "deprecated", nullptr },
};

template <std::size_t N>
std::vector<std::string> words(std::uint64_t flags, const Flag (&table)[N]) {
    std::vector<std::string> found;
    for (const Flag& flag : table) {
        if (flags & flag.bit) {
            found.push_back(flag.word);
        }
    }
    return found;
}

void removeWord(std::vector<std::string>& words, const std::string& word) {
    words.erase(std::remove(words.begin(), words.end(), word), words.end());
}

// The shortest decimal that gives the same 32-bit float, never with an exponent.
std::string numberText(float value) {
    if (!std::isfinite(value)) {
        return "0.0";
    }
    char buffer[64];
    std::string text;
    for (int digits = 6; digits < 10; ++digits) {
        const auto written = std::to_chars(buffer, buffer + sizeof(buffer), double(value), std::chars_format::general, digits);
        text.assign(buffer, written.ptr);
        double parsed = 0;
        std::from_chars(text.data(), text.data() + text.size(), parsed);
        if (float(parsed) == value) {
            break;
        }
    }

    const std::size_t e = text.find('e');
    if (e != std::string::npos) {
        const int exponent = std::stoi(text.substr(e + 1));
        const bool isNegative = text[0] == '-';
        std::string digits = text.substr(isNegative ? 1 : 0, e - (isNegative ? 1 : 0));
        std::size_t point = digits.find('.');
        if (point == std::string::npos) {
            point = digits.size();
        }
        else {
            digits.erase(point, 1);
        }
        const int position = int(point) + exponent;    // Where the point goes in the digits
        if (position <= 0) {
            digits = "0." + std::string(std::size_t(-position), '0') + digits;
        }
        else if (std::size_t(position) >= digits.size()) {
            digits.append(std::size_t(position) - digits.size(), '0');
        }
        else {
            digits.insert(std::size_t(position), ".");
        }
        text = (isNegative ? "-" : "") + digits;
    }
    return text.find('.') == std::string::npos ? text + ".0" : text;
}

std::string quoted(std::string text) {
    text = replaced(std::move(text), "\\", "\\\\");
    text = replaced(std::move(text), "\"", "\\\"");
    text = replaced(std::move(text), "\n", "\\n");
    return "\"" + replaced(std::move(text), "\r", "") + "\"";
}

bool isEnumEnd(const std::string& value) {
    return endsWith(lower(value), "_max");
}

std::string element(const std::string& name, int index) {
    return name + "(" + std::to_string(index) + ")";
}

// Two slashes in a comment would end it for UDK, except in addresses such as https://...
std::string withoutSlashes(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const bool isPair = text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/';
        if (!isPair || (i > 0 && text[i - 1] == ':')) {
            out += text[i];
            continue;
        }
        while (i + 1 < text.size() && text[i + 1] == '/') {
            ++i;
        }
        out += ' ';
    }
    return out;
}

// UDK's compiler takes a declaration that is commented out for the comment of the next variable. If the
// older dummies were generated, that is something like: var Car_TA Car;   Car_TA is filtered out
bool isLeftOut(const std::string& text) {
    for (std::size_t end = text.find(";  "); end != std::string::npos; end = text.find(";  ", end + 1)) {
        std::size_t start = text.find_first_not_of(' ', end + 1);
        if (start == std::string::npos) {
            return false;
        }
        const std::string_view reason = std::string_view(text).substr(start);
        const std::string_view rest = reason.substr(std::min(reason.find(' '), reason.size()));
        if (startsWith(reason, "only for C++") || startsWith(rest, " is filtered out") || startsWith(rest, " is missing") || startsWith(rest, " has it")) {
            return true;
        }
    }
    return false;
}

// Native pointers and containers, which scripts cannot use. Those in structs stay, because a struct could
// end up empty.
bool isForCpp(const Property& property) {
    const Object* type = (property.inner ? *property.inner : property).reference;
    return (property.flags & PROPERTY_NATIVE) && type && (type->name == "Pointer" || endsWith(type->name, "_Mirror"));
}

// Callbacks and tables that the compiler adds
bool isHiddenVariable(const std::string& name) {
    return isWord(name) && ((startsWith(name, "__") && endsWith(name, "__Delegate") && name.size() > 12)
        || (startsWith(name, "VfTable_") && name.size() > 8));
}

}

Writer::Writer(World& world, Target* target, const Comments& comments, std::vector<World*> older) :
    mWorld(world),
    mTarget(target),
    mComments(comments)
{
    static const Comments none;
    for (World* other : older) {
        mOlder.push_back(std::make_unique<Writer>(*other, nullptr, none));
    }
}

// ---------- what UDK knows ----------

std::string Writer::leaveOut(const std::string& reason) {
    static const std::string missing = " is missing";
    std::string shown = reason;
    if (mTarget && endsWith(reason, missing)) {
        const std::string name = reason.substr(0, reason.size() - missing.size());
        if (mTarget->isFiltered(name)) {
            shown = name + " is filtered out";
        }
    }
    ++mLeftOut[shown];
    return "  // " + shown;
}

bool Writer::isMissing(const Object* object) const {
    return mTarget && object && !mTarget->has(object);
}

std::string Writer::missingType(const Property& property) {
    if (!mTarget) {
        return {};
    }
    if (property.type == Type::Map) {
        return "map";
    }
    if (property.inner) {
        return missingType(*property.inner);
    }
    if (typeName(property, "") == "?") {
        return property.object->className;    // A type that only the game has
    }
    const Object* type = property.reference;
    if (property.type == Type::Delegate && type) {
        if (!mTarget->hasDelegate(property.reference)) {
            return type->name;
        }
        type = type->outer();
    }
    if (property.type == Type::Class) {
        type = property.metaClass;
    }
    for (const Object* object : { type, static_cast<const Object*>(property.sizeEnum) }) {
        if (isMissing(object)) {
            return object->name;
        }
    }
    return {};
}

// ---------- classes ----------

std::string Writer::writeClass(Class* c) {
    Lines blocks;
    blocks.push_back("// " + c->name() + " of " + c->object->package->title() + ", generated by dummygen. Declarations only.\n" + comment(*c) + header(c));

    Lines constants;
    for (const Const* constantField : c->allReversed<Const>()) {
        constants.push_back(constant(*constantField));
    }
    if (!constants.empty()) {
        blocks.push_back(join(constants, "\n"));
    }
    for (const Enum* e : c->allReversed<Enum>()) {
        if (!mTarget->isMoved(*e)) {
            blocks.push_back(enumeration(*e));
        }
    }
    for (Struct* s : c->allReversed<Struct>()) {
        if (!mTarget->isMoved(*s)) {
            blocks.push_back(structure(s, c));
        }
    }

    Lines variables;
    for (const Property* property : c->all<Property>()) {
        if (isHiddenVariable(property->name()) || isMadeByCompiler(property->name())) {
            continue;
        }
        // A variable that a parent class in UDK already has cannot be declared again
        const std::string parent = inheritedFrom(c, *property);
        variables.push_back(parent.empty() ? variable(*property, c->name())
            : "//var " + property->name() + ";" + leaveOut(parent + " has it"));
    }
    if (!variables.empty()) {
        blocks.push_back(join(variables, "\n"));
    }

    Lines functions;
    for (Function* f : c->allReversed<Function>()) {
        if (!isMadeByCompiler(f->name())) {
            functions.push_back(function(f, c->name()));
        }
    }
    if (!functions.empty()) {
        blocks.push_back(join(functions, "\n"));
    }
    for (State* s : c->allReversed<State>()) {
        blocks.push_back(state(s, c->name()));
    }

    Object* object = mWorld.resolve(c->defaultObject);
    if (object && !isInterface(c)) {
        Lines lines = { "defaultproperties", "{" };
        const Lines values = defaultLines(c, object);
        lines.insert(lines.end(), values.begin(), values.end());
        lines.push_back("}");
        blocks.push_back(join(lines, "\n"));
    }
    return join(blocks, "\n\n") + "\n";
}

std::string Writer::writeTypes(const std::string& package, const std::vector<Field*>& types) {
    std::string head = "// Generated by dummygen: what the game adds to classes that UDK has.\nclass " + mTarget->typesName(package) + " extends Object\n\tabstract";
    for (const std::string& name : mTarget->dependenciesOfTypes(package, types)) {
        head += "\n\tdependson(" + name + ")";
    }
    Lines blocks = { head + ";" };
    std::vector<Struct*> structs;
    for (Field* field : types) {
        if (const auto* e = as<Enum>(field)) {
            blocks.push_back(enumeration(*e));
        }
        else if (isStruct(field)) {
            structs.push_back(static_cast<Struct*>(field));
        }
    }
    for (Struct* s : mTarget->ordered(structs)) {
        blocks.push_back(structure(s, nullptr));
    }
    return join(blocks, "\n\n") + "\n";
}

std::string Writer::header(Class* c) {
    Lines dependencies;
    for (const std::string& name : mTarget->dependencies(c)) {
        dependencies.push_back("dependson(" + name + ")");
    }
    if (isInterface(c)) {
        std::string head = "interface " + c->name();
        if (c->super && c->super->name != "Interface") {
            head += " extends " + c->super->name;
        }
        for (const std::string& dependency : dependencies) {
            head += "\n\t" + dependency;
        }
        return head + ";";
    }

    Class* parent = mWorld.fieldAs<Class>(c->super);
    Lines options;
    for (const ClassFlag& flag : CLASS_FLAGS) {
        const bool isInherited = flag.opposite && parent && (parent->flags & flag.bit);
        if ((c->flags & flag.bit) && !isInherited) {
            options.push_back(flag.word);
        }
        else if (isInherited && !(c->flags & flag.bit)) {
            options.push_back(flag.opposite);
        }
    }
    if ((c->flags & CLASS_CONFIG) && !(parent && (parent->flags & CLASS_CONFIG) && parent->config == c->config)) {
        options.push_back(c->config != "None" ? "config(" + c->config + ")" : "config");
    }
    if (mWorld.isA(c, "Actor") && bool(c->flags & CLASS_PLACEABLE) != (parent && (parent->flags & CLASS_PLACEABLE))) {
        options.push_back(c->flags & CLASS_PLACEABLE ? "placeable" : "notplaceable");
    }

    Lines interfaces;
    for (Object* object : c->interfaces) {
        if (object && mTarget->canImplement(c, object)) {
            interfaces.push_back(object->name);
        }
    }
    if (!interfaces.empty()) {
        options.push_back("implements(" + join(interfaces, ", ") + ")");
    }
    options.insert(options.end(), dependencies.begin(), dependencies.end());

    const auto addNames = [&options](const std::string& word, const Lines& names, const Lines& without) {
        Lines added;
        for (const std::string& name : names) {
            if (std::find(without.begin(), without.end(), name) == without.end()) {
                added.push_back(name);
            }
        }
        if (!added.empty()) {
            options.push_back(word + "(" + join(added, ", ") + ")");
        }
        };
    addNames("hidecategories", c->hide, parent ? parent->hide : Lines());
    addNames("dontsortcategories", c->dontSort, parent ? parent->dontSort : Lines());
    addNames("autoexpandcategories", c->expand, parent ? parent->expand : Lines());
    addNames("autocollapsecategories", c->collapse, parent ? parent->collapse : Lines());
    addNames("classgroup", c->groups, {});
    addNames("showcategories", parent ? parent->hide : Lines(), c->hide);
    if (c->scriptOrder && !(parent && parent->scriptOrder)) {
        options.push_back("forcescriptorder(true)");
    }

    std::string head = "class " + c->name();
    if (c->super) {
        head += " extends " + c->super->name;
    }
    const bool isInherited = parent && parent->within && c->within && parent->within->name == c->within->name;
    if (c->within && !isMissing(c->within) && c->within->name != "Object" && !isInherited) {
        head += " within " + c->within->name;
    }
    for (const std::string& option : options) {
        head += "\n\t" + option;
    }
    return head + ";";
}

bool Writer::isInterface(Class* c) {
    return (c->flags & CLASS_INTERFACE) && mWorld.isA(c, "Interface");
}

std::string Writer::comment(const Field& field, const std::string& indent) const {
    const auto found = mComments.find(field.object->key);
    if (found == mComments.end()) {
        return {};
    }
    std::string text;
    for (const auto& [name, value] : found->second) {
        if (name == "ToolTip") {
            text = withoutSlashes(replaced(trimmed(value), "*/", "* /"));
        }
    }
    if (text.empty() || isLeftOut(text)) {
        return {};
    }
    // UDK overlooks the end of a comment behind // in the same line
    if (text.find('\n') == std::string::npos && text.find("//") == std::string::npos) {
        return indent + "/** " + text + " */\n";
    }
    std::string out = indent + "/**\n";
    for (const std::string& line : splitLines(text)) {
        out += trimmedEnd(indent + " * " + trimmed(line)) + "\n";
    }
    return out + indent + " */\n";
}

// ---------- constants, enums and structs ----------

std::string Writer::constant(const Const& c) const {
    // 10800q is a 64-bit number in the game
    std::string value = c.value;
    std::size_t end = !value.empty() && value[0] == '-' ? 1 : 0;
    const std::size_t start = end;
    while (end < value.size() && isDigit(value[end])) {
        ++end;
    }
    if (end > start && end < value.size() && value.find_first_not_of("qiulQIUL", end) == std::string::npos) {
        value.resize(end);
    }
    return "const " + c.name() + " = " + value + ";";
}

std::string Writer::enumeration(const Enum& e, const std::string& indent) const {
    std::vector<std::string> values = e.values;
    if (!values.empty() && isEnumEnd(values.back())) {
        values.pop_back();    // UDK adds it again
    }
    for (std::string& value : values) {
        value = indent + "\t" + value;
    }
    return comment(e, indent) + indent + "enum " + e.name() + "\n" + indent + "{\n" + join(values, ",\n") + "\n" + indent + "};";
}

// The class is null for structs in a _Types_ class.
std::string Writer::structure(Struct* s, Class* c) {
    std::uint32_t flags = s->flags;
    if (flags & 0x20) {
        flags &= ~0x10u;    // immutable means atomic
    }
    if (flags & 0x80) {
        flags &= ~0x100u;
    }
    Lines head = words(flags, STRUCT_FLAGS);
    head.insert(head.begin(), "struct");
    head.push_back(s->name());
    if (s->super) {
        head.push_back("extends");
        head.push_back(mTarget->scope(s, c) + s->super->name);
    }

    Lines lines;
    for (const Enum* e : s->allReversed<Enum>()) {
        lines.push_back(enumeration(*e, "\t"));
    }
    for (const Property* property : s->all<Property>()) {
        lines.push_back(variable(*property, s->name(), "\t"));
    }
    const Lines values = valueLines(mWorld.structDefaults(s), s, nullptr, {}, "\t\t", !s->super);
    if (!values.empty()) {
        lines.insert(lines.end(), { "", "\tstructdefaultproperties", "\t{" });
        lines.insert(lines.end(), values.begin(), values.end());
        lines.push_back("\t}");
    }
    return comment(*s) + join(head, " ") + "\n{\n" + join(lines, "\n") + "\n};";
}

// ---------- variables ----------

std::string Writer::typeName(const Property& property, const std::string& owner) const {
    const Object* type = property.reference;
    switch (property.type) {
    case Type::Array: {
        const std::string inner = typeName(*property.inner, owner);
        return "array<" + inner + (endsWith(inner, ">") ? " >" : ">");
    }
    case Type::Class:
        return property.metaClass && property.metaClass->name != "Object" ? "class<" + property.metaClass->name + ">" : "class";
    case Type::Delegate: {
        if (!type) {
            return "delegate";
        }
        const Object* home = type->outer();
        return "delegate<" + (home && !sameText(home->name, owner) ? home->name + "." : "") + type->name + ">";
    }
    default:
        break;
    }
    if (type) {
        return type->name;
    }
    switch (property.type) {
    case Type::Bool: return "bool";
    case Type::Int: return "int";
    case Type::Float: return "float";
    case Type::String: return "string";
    case Type::Name: return "name";
    case Type::QWord: return "qword";
    case Type::Byte: return "byte";
    case Type::Map: return "map{}";
    default: return "?";
    }
}

// What was written in front of the type, except for what the compiler adds by itself.
std::vector<std::string> Writer::modifiers(const Property& property) const {
    Lines found = words(property.flags, VARIABLE_FLAGS);
    const Type type = (property.inner ? *property.inner : property).type;
    const bool isComponent = property.type == Type::Component || type == Type::Component;
    if (isComponent || ((property.flags & 0x200000) && !(property.flags & 0x800000))) {
        removeWord(found, "export");
        removeWord(found, "editinline");
    }
    if (property.flags & 0x40000) {
        removeWord(found, "config");
    }
    if (property.flags & PROPERTY_LOCALIZED) {
        removeWord(found, "const");
    }
    if (!isObjectType(type) && type != Type::Map) {
        removeWord(found, "export");
    }
    // UDK only takes native variables in native classes, which dummies cannot be. Neither they nor
    // transient ones are saved in maps
    if (property.flags & PROPERTY_NATIVE) {
        removeWord(found, "native");
        removeWord(found, "transient");
        found.push_back("transient");
    }
    return found;
}

// The owner is the name of the class or struct, which is the default category.
std::string Writer::variable(const Property& property, const std::string& owner, const std::string& indent) {
    std::string line = "var";
    if (property.flags & PROPERTY_EDIT) {
        const bool isDefault = property.category == owner || property.category == "None";
        line += "(" + (isDefault ? "" : property.category) + ")";
    }
    for (const std::string& word : modifiers(property)) {
        if (indent.empty() || word != "config") {
            line += " " + word;
        }
    }
    line += " " + typeName(property, owner) + " " + property.name();
    if (property.size > 1) {
        line += "[" + (property.sizeEnum ? property.sizeEnum->name : std::to_string(property.size)) + "]";
    }
    const auto found = mComments.find(property.object->key);
    if (found != mComments.end()) {
        Lines tags;
        for (const auto& [name, value] : found->second) {
            if (name != "ToolTip") {
                tags.push_back(name + "=" + value);
            }
        }
        if (!tags.empty()) {
            line += "<" + join(tags, "|") + ">";
        }
    }
    line += ";";

    const std::string missing = missingType(property);
    if (!missing.empty()) {
        if ((property.flags & PROPERTY_EDIT) && mTarget->isFiltered(missing)) {
            mLostSettings[owner].emplace_back(property.name(), missing);
        }
        return indent + "//" + line + leaveOut(missing + " is missing");
    }
    if (indent.empty() && isForCpp(property)) {
        return "//" + line + leaveOut("only for C++");
    }
    return comment(property, indent) + indent + line;
}

std::string Writer::inheritedFrom(Class* c, const Property& property) {
    const std::vector<Struct*> parents = mTarget->chain(c);
    for (std::size_t i = 1; i < parents.size(); ++i) {
        for (const Property* other : parents[i]->all<Property>()) {
            if (sameText(other->name(), property.name())) {
                return parents[i]->name();
            }
        }
    }
    return {};
}

// ---------- functions ----------

// Its signature with an empty body.
std::string Writer::function(Function* f, const std::string& owner, const std::string& indent) {
    const std::uint32_t flags = f->flags;
    const bool isDelegate = (flags & FUNCTION_DELEGATE) != 0;
    const bool isOperator = (flags & FUNCTION_OPERATOR) != 0;
    Lines line = words(flags, FUNCTION_FLAGS);
    if ((flags & FUNCTION_PRIVATE) || isDelegate) {
        removeWord(line, "final");
    }
    if (flags & FUNCTION_CLIENT) {
        removeWord(line, "simulated");
    }
    if (flags & FUNCTION_NET) {
        line.insert(line.begin(), std::string(flags & FUNCTION_RELIABLE ? "reliable " : "unreliable ") + (flags & FUNCTION_SERVER ? "server" : "client"));
    }
    if (isDelegate) {
        line.push_back("delegate");
    }
    else if (isOperator) {
        line.push_back(flags & FUNCTION_PREOPERATOR ? "preoperator"
            : f->precedence > 0 ? "operator(" + std::to_string(f->precedence) + ")" : "postoperator");
    }
    else {
        line.push_back(flags & FUNCTION_EVENT ? "event" : "function");
    }

    const Property* result = nullptr;
    std::vector<const Property*> parameters;
    std::string reason;
    for (const Property* property : f->all<Property>()) {
        if (!(property->flags & PROPERTY_PARAMETER)) {
            continue;
        }
        if (reason.empty()) {
            const std::string missing = missingType(*property);
            reason = missing.empty() ? "" : missing + " is missing";
        }
        if ((property->flags & PROPERTY_RETURN) && !result) {
            result = property;
        }
        else {
            parameters.push_back(property);
        }
    }
    if (result) {
        line.push_back(typeName(*result, owner));
    }
    Lines shown;
    for (const Property* parameter : parameters) {
        Lines part = words(parameter->flags, PARAMETER_FLAGS);
        part.push_back(typeName(*parameter, owner));
        part.push_back(parameter->name() + (parameter->size > 1 ? "[" + std::to_string(parameter->size) + "]" : ""));
        shown.push_back(join(part, " "));
    }
    line.push_back((isOperator ? f->friendlyName : f->name()) + "(" + join(shown, ", ") + ")");

    if (isOperator || (flags & (FUNCTION_ITERATOR | FUNCTION_LATENT))) {
        reason = "needs native code";
    }
    else {
        const std::string parent = overriddenIn(f);
        if (!parent.empty()) {
            reason = "overrides " + parent;
        }
    }
    auto* home = mWorld.fieldAs<Class>(f->object->outer());
    const bool isInInterface = home && isInterface(home);
    if (isInInterface && (flags & FUNCTION_STATIC)) {
        reason = "static, in an interface";
    }
    if (!reason.empty()) {
        return indent + "//" + join(line, " ") + ";" + leaveOut(reason);
    }
    return comment(*f, indent) + indent + join(line, " ") + (isInInterface ? ";" : " {}");
}

// The class that already has this function. An empty one would switch the original off.
std::string Writer::overriddenIn(Function* f) {
    auto* outer = mWorld.fieldAs<Struct>(f->object->outer());
    const bool isInState = outer && outer->kind == FieldKind::State;
    if (isInState) {
        outer = mWorld.fieldAs<Struct>(outer->object->outer());
    }
    const std::vector<Struct*> parents = mTarget->chain(outer);
    for (std::size_t i = isInState ? 0 : 1; i < parents.size(); ++i) {
        for (const Function* other : parents[i]->all<Function>()) {
            if (sameText(other->name(), f->name())) {
                return parents[i]->name();
            }
        }
    }
    return {};
}

std::string Writer::state(State* s, const std::string& owner) {
    std::string head;
    if (s->flags & 0x2) {
        head += "auto ";
    }
    if (s->flags & 0x4) {
        head += "simulated ";
    }
    head += std::string("state") + (s->flags & 0x1 ? "()" : "") + " " + s->name();
    if (s->super && s->super->name != s->name()) {
        head += " extends " + s->super->name;
    }
    std::string body;
    for (Function* f : s->allReversed<Function>()) {
        if (!isMadeByCompiler(f->name())) {
            body += function(f, owner, "\t") + "\n";
        }
    }
    return comment(*s) + head + "\n{\n" + body + "}";
}

// ---------- default values ----------

std::vector<std::string> Writer::defaultLines(Class* c, Object* object) {
    Lines lines;
    for (Object* inner : mWorld.inside(object)) {
        const Lines block = subobject(inner, "\t");
        lines.insert(lines.end(), block.begin(), block.end());
    }
    Class* parent = mWorld.fieldAs<Class>(c->super);
    const Lines values = valueLines(mWorld.defaults(object), c, object, parent ? mWorld.classDefaults(parent) : Values(), "\t");
    lines.insert(lines.end(), values.begin(), values.end());

    if (!mOlder.empty() && mWorld.isA(c, "Actor")) {
        for (const auto& [name, block] : icons(c)) {
            lines.insert(lines.begin(), block.begin(), block.end());
            lines.push_back("\tComponents.Add(" + name + ")");
        }
    }
    return lines;
}

// Lines for the values of an object or struct. Plain ones inherit nothing, so zeros can be left out.
std::vector<std::string> Writer::valueLines(const Values& values, Struct* type, Object* of, const Values& inherited,
    const std::string& indent, bool isPlain) {
    Lines lines;
    for (const Values::Entry& entry : values) {
        const Property* property = type ? mWorld.member(type, entry.name) : nullptr;
        const Value* current = &entry.value;
        std::string name = entry.name;
        if ((name == "ReplacementPrimitive" && current->is(Value::Kind::None))
            || (property && (property->flags & PROPERTY_TRANSIENT) && current->isEmpty())) {
            continue;
        }
        if (isPlain) {
            const Value zero = zeroOf(*current);
            if (isSame(*current, &zero)) {
                continue;
            }
        }
        const Value* before = inherited.find(name, entry.index);
        if (isSame(*current, before)) {
            continue;
        }
        if (startsWith(name, "__") && endsWith(name, "__Delegate") && name.size() >= 12) {
            name = name.substr(2, name.size() - 12);
            if (current->is(Value::Kind::Struct) && current->fields->find("Function", 0)) {
                current = current->fields->find("Function", 0);
            }
        }
        const std::string key = entry.index != 0 || (property && property->size > 1) ? element(name, entry.index) : name;
        if (property && property->type == Type::Delegate && current->is(Value::Kind::Struct)) {
            const Value* function = current->fields->find("Function", 0);
            if (function && function->text != "None") {
                lines.push_back(indent + "//" + name + leaveOut("a callback"));
            }
            continue;
        }
        std::string reason = refusal(property, type, property ? property->name() : name);
        if (reason.empty()) {
            reason = beyondEnd(property, entry.index);
        }
        if (current->is(Value::Kind::Unknown)) {
            lines.push_back(indent + "//" + key + leaveOut(current->text));
            continue;
        }

        const auto addLine = [&](const Value& item, const std::string& itemKey, const Property* itemProperty, bool isElement) {
            const Text text = value(item, itemProperty, of, isElement);
            const std::string& problem = reason.empty() ? text.problem : reason;
            if (mTarget && text.text == "()" && !isElement) {
                return;
            }
            const std::string line = itemKey.empty() ? name + ".Add(" + text.text + ")" : itemKey + "=" + text.text;
            lines.push_back(problem.empty() ? indent + line : indent + "//" + line + leaveOut(problem));
            };
        const Property* inner = property && property->inner ? property->inner.get() : nullptr;
        if (!current->is(Value::Kind::List)) {
            addLine(*current, key, inner ? inner : property, false);
            continue;
        }

        // An array that starts with what is inherited only needs the rest
        const std::vector<Value>& list = *current->list;
        std::size_t start = 0;
        if (before && before->is(Value::Kind::List)) {
            const std::vector<Value>& old = *before->list;
            start = old.size();
            for (std::size_t i = 0; i < old.size(); ++i) {
                if (i >= list.size() || !isSame(list[i], &old[i])) {
                    start = 0;
                    lines.push_back(indent + (reason.empty() ? "" : "//") + name + ".Empty");
                    break;
                }
            }
        }
        const bool isComponents = inner && inner->type == Type::Component;
        for (std::size_t i = start; i < list.size(); ++i) {
            if (!isComponents) {
                addLine(list[i], element(name, int(i)), inner ? inner : property, true);
            }
            else if (!list[i].is(Value::Kind::None)) {
                addLine(list[i], {}, inner, true);
            }
        }
    }
    return lines;
}

// Why UDK would not take a value for a variable, or an empty string.
std::string Writer::refusal(const Property* property, Struct* type, const std::string& name) {
    if (!mTarget) {
        return {};
    }
    const Property* known = mTarget->member(type, name);
    if (!known) {
        return name + " is missing";
    }
    if (known->flags & PROPERTY_CONFIG) {
        return "set in an .ini file";
    }
    if (known->flags & PROPERTY_LOCALIZED) {
        return "set in a localization file";
    }
    const std::string missing = missingType(*known);
    if (!missing.empty()) {
        return missing + " is missing";
    }
    return property && known->object->className != property->object->className ? "another type in UDK" : "";
}

// An array with the size of an enum is shorter if UDK's version of that enum has fewer values.
std::string Writer::beyondEnd(const Property* property, int index) {
    if (!mTarget || !property || !property->sizeEnum) {
        return {};
    }
    const auto* e = as<Enum>(mTarget->field(property->sizeEnum));
    if (!e) {
        return {};
    }
    const auto count = e->values.size() - std::size_t(std::count_if(e->values.begin(), e->values.end(), isEnumEnd));
    return index >= int(count) ? e->name() + " is shorter in UDK" : "";
}

// New ones are elements of an array, so a struct starts with its own default values.
Writer::Text Writer::value(const Value& v, const Property* property, Object* of, bool isNew) {
    switch (v.kind) {
    case Value::Kind::None:
        return { "None", {} };
    case Value::Kind::Bool:
        return { v.integer ? "true" : "false", {} };
    case Value::Kind::Int:
        return { std::to_string(v.integer), {} };
    case Value::Kind::QWord:
        if (mTarget && property && property->type == Type::QWord) {
            // A struct in UDK
            const auto bits = std::uint64_t(v.integer);
            return { "(A=" + std::to_string(std::int32_t(std::uint32_t(bits))) + ",B=" + std::to_string(std::int32_t(std::uint32_t(bits >> 32))) + ")", {} };
        }
        return { std::to_string(std::uint64_t(v.integer)), {} };
    case Value::Kind::Float:
        return { numberText(v.number), {} };
    case Value::Kind::Text:
        return { quoted(v.text), {} };
    case Value::Kind::Name:
        return { isWord(v.text) ? v.text : "\"" + v.text + "\"", {} };
    case Value::Kind::Enum: {
        const bool isKnown = !mTarget || !property || !property->reference || mTarget->hasValue(property->reference, v.text);
        return { v.text, isKnown ? "" : v.text + " is missing" };
    }
    case Value::Kind::Object:
        return reference(v.object, of);
    case Value::Kind::Unknown:
        return { "()", v.text };
    case Value::Kind::List: {
        Lines parts;
        std::string problem;
        for (const Value& item : *v.list) {
            Text text = value(item, property && property->inner ? property->inner.get() : property, of, true);
            parts.push_back(std::move(text.text));
            problem = problem.empty() ? text.problem : problem;
        }
        return { "(" + join(parts, ",") + ")", problem };
    }
    case Value::Kind::Struct:
        return fieldsValue(*v.fields, property, of, isNew);
    }
    return {};
}

Writer::Text Writer::fieldsValue(const Values& fields, const Property* property, Object* of, bool isNew) {
    Struct* s = property && property->type == Type::Struct ? mWorld.fieldAs<Struct>(property->reference) : nullptr;
    const Values defaults = s && isNew ? mWorld.structDefaults(s) : Values();
    Lines parts;
    std::string problem;
    for (const Values::Entry& entry : fields) {
        const Value& item = entry.value;
        const Property* member = s ? mWorld.member(s, entry.name) : nullptr;
        if (s && isNew) {
            const Value* start = defaults.find(entry.name, entry.index);
            const Value zero = zeroOf(item);
            if (isSame(item, start ? start : &zero)) {
                continue;
            }
        }
        if (item.is(Value::Kind::Unknown) || (item.is(Value::Kind::None) && entry.name == "ReplacementPrimitive")
            || (item.is(Value::Kind::List) && item.list->empty())) {
            continue;
        }
        if (s && mTarget) {
            const Property* known = mTarget->member(s, entry.name);
            if (!known || !missingType(*known).empty()) {
                continue;    // The other fields still count
            }
        }
        // UDK takes localized ones only from .int files
        if (mTarget && member && ((member->type == Type::QWord && item.isEmpty()) || (member->flags & PROPERTY_LOCALIZED))) {
            continue;
        }
        const Text text = value(item, member, of, isNew);
        problem = problem.empty() ? text.problem : problem;
        if (mTarget && text.text == "()") {
            continue;
        }
        const bool isArray = entry.index != 0 || (member && member->size > 1);
        parts.push_back(entry.name + (isArray ? "[" + std::to_string(entry.index) + "]" : "") + "=" + text.text);
    }
    return { "(" + join(parts, ",") + ")", problem };
}

Writer::Text Writer::reference(Object* object, Object* of) {
    if (object->className == "Class") {
        return { "class'" + object->name + "'", isMissing(object) ? object->name + " is missing" : "" };
    }
    // Objects inside of the same class are only called by their name
    const Object* root = of;
    while (root && root->outer() && root->outer()->isInDefault()) {
        root = root->outer();
    }
    std::string missing;    // Then the whole block is a comment
    for (const Object* o = object; o->outer(); o = o->outer()) {
        if (isMissing(o->classObject())) {
            missing = o->className;
        }
        if (o->outer() == root) {
            if (!mTarget || (missing.empty() && !isAbsent(object))) {
                return { object->name, {} };
            }
            return { object->name, (missing.empty() ? object->name : missing) + " is missing" };
        }
    }

    std::string path = object->path;
    if (!object->isImport() && object->isInDefault()) {
        path.erase(0, path.find('.') + 1);
    }
    const std::string text = object->className + "'" + path + "'";
    if (mTarget && path.find("Default__") != std::string::npos) {
        return { text, "a part of another class" };
    }
    if (mTarget && !mTarget->hasAsset(object)) {
        return { text, "not a package of UDK" };
    }
    return { text, {} };
}

bool Writer::isAbsent(Object* object) {
    // Up to where it was added, across packages
    const Object* first = object;
    for (int depth = 0; object && depth < 1000; ++depth) {
        if (mTarget->udk().find(object->key)) {
            return false;
        }
        first = object;
        Object* base = object->namesake();
        Object* resolved = mWorld.resolve(base);
        object = resolved ? resolved : base;
    }
    const std::string package = firstPart(first->key);
    if (!mTarget->udk().hasPackage(package)) {
        return false;
    }
    const Object* outer = first->outer();
    if (!outer) {
        return true;
    }
    for (const auto& [key, c] : mTarget->written()) {
        if (outer->key == package + ".default__" + lower(c->name())) {
            return false;
        }
    }
    return true;
}

// A Begin Object block, or nothing if it does not add anything.
std::vector<std::string> Writer::subobject(Object* object, const std::string& indent) {
    auto* type = mWorld.fieldAs<Class>(object->classObject());
    Object* base = object->namesake();
    Lines inner;
    for (Object* other : mWorld.inside(object)) {
        const Lines block = subobject(other, indent + "\t");
        inner.insert(inner.end(), block.begin(), block.end());
    }
    Values inherited;
    if (Object* source = mWorld.resolve(base)) {
        inherited = mWorld.defaults(source);
    }
    else if (type && !base) {
        inherited = mWorld.classDefaults(type);
    }
    const Lines values = valueLines(mWorld.defaults(object), type, object, inherited, indent + "\t");
    if (base && values.empty() && inner.empty()) {
        return {};
    }

    const bool isTypeMissing = isMissing(object->classObject());
    const std::string head = std::string("Begin Object ") + (base ? "" : "Class=" + object->className + " ") + "Name=" + object->name;
    if (isTypeMissing || (base && mTarget && isAbsent(object))) {
        return { indent + "//" + head + leaveOut((isTypeMissing ? object->className : object->name) + " is missing") };
    }
    Lines lines = { indent + head };
    lines.insert(lines.end(), inner.begin(), inner.end());
    lines.insert(lines.end(), values.begin(), values.end());
    lines.push_back(indent + "End Object");
    return lines;
}

// What older dummies show in the editor for an actor: blocks for the sprites and arrows that they added.
std::vector<std::pair<std::string, std::vector<std::string>>> Writer::icons(Class* c) {
    std::unordered_set<std::string> known;
    for (Struct* parent : mTarget->chain(c)) {
        auto* parentClass = as<Class>(parent);
        for (World* world : { &mWorld, &mTarget->udk() }) {
            Object* object = parentClass ? world->resolve(parentClass->defaultObject) : nullptr;
            if (object) {
                for (const Object* inner : world->inside(object)) {
                    known.insert(lower(inner->name));
                }
            }
        }
    }

    std::vector<std::pair<std::string, Lines>> blocks;
    for (const std::unique_ptr<Writer>& older : mOlder) {
        const Class* old = older->mWorld.classNamed(c->name());
        Object* object = old ? older->mWorld.resolve(old->defaultObject) : nullptr;
        if (!object) {
            continue;
        }
        for (Object* inner : older->mWorld.inside(object)) {
            if ((inner->className != "SpriteComponent" && inner->className != "ArrowComponent") || inner->namesake()) {
                continue;
            }
            if (known.insert(lower(inner->name)).second) {
                blocks.emplace_back(inner->name, older->subobject(inner, "\t"));
            }
        }
    }
    return blocks;
}

}
