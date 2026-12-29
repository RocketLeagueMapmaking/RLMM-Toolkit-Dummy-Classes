#include "Script.hpp"

#include "Text.hpp"

#include <algorithm>
#include <map>

namespace dummygen {

namespace {

const int MAX_DEPTH = 32;    // Of fields in fields. Real ones have less than 10

std::unique_ptr<Field> decodeField(Object* object, int depth);

std::unique_ptr<Property> decodeInner(Object* object, int depth) {
    if (!object) {
        throw PackageError("an array without a type");
    }
    std::unique_ptr<Field> field = decodeField(object, depth);
    if (field->kind != FieldKind::Property) {
        throw PackageError("an array of something that is not a type");
    }
    return std::unique_ptr<Property>(static_cast<Property*>(field.release()));
}

void readProperty(Reader& reader, Property& property, int licensee, int depth) {
    property.size = reader.readU16();
    reader.readU16();
    property.flags = reader.readU64();
    property.category = reader.readName();
    property.sizeEnum = reader.readObject();
    if (property.flags & PROPERTY_REPLICATED) {
        reader.readU16();    // Where its condition is
    }
    if (licensee >= 11) {
        reader.readText();    // Its name again
    }
    switch (property.type) {
    case Type::Byte:
    case Type::Struct:
        property.reference = reader.readObject();
        break;
    case Type::Object:
    case Type::Component:
    case Type::Interface:
    case Type::Class:
        property.reference = reader.readObject();
        if (licensee >= 32) {
            reader.readName();
        }
        if (property.type == Type::Class) {
            property.metaClass = reader.readObject();
        }
        break;
    case Type::Bool:
        if (licensee > 32) {
            reader.readU32();    // 0 or 1. Seen in 34: probably where a new group of bits starts
        }
        break;
    case Type::Delegate:
        property.reference = reader.readObject();
        reader.readObject();
        break;
    case Type::Array:
        property.inner = decodeInner(reader.readObject(), depth + 1);
        break;
    case Type::Map:
        reader.readObject();
        reader.readObject();
        break;
    default:
        break;
    }
}

void readClass(Reader& reader, Class& c, int licensee) {
    c.flags = reader.readU32();
    if (licensee >= 1) {
        reader.readU32();
    }
    c.within = reader.readObject();
    c.config = reader.readName();
    for (std::int32_t i = reader.readCount(12); i > 0; --i) {    // Components by name
        reader.readName();
        reader.readObject();
    }
    for (std::int32_t i = reader.readCount(8); i > 0; --i) {
        c.interfaces.push_back(reader.readObject());
        reader.readI32();
    }
    c.dontSort = reader.readNames();
    c.hide = reader.readNames();
    c.expand = reader.readNames();
    c.collapse = reader.readNames();
    c.scriptOrder = reader.readI32() != 0;
    c.groups = reader.readNames();
    c.nativeName = reader.readText();
    if (licensee >= 21) {
        reader.readText();
        reader.readI32();
        reader.readNames();
    }
    reader.readName();    // Its DLL
    c.defaultObject = reader.readObject();
    if (licensee > 0) {
        for (std::int32_t i = reader.readCount(12); i > 0; --i) {    // All states by name
            reader.readName();
            reader.readI32();
        }
    }
}

void readStruct(Reader& reader, Struct& s, int licensee, int depth) {
    s.super = reader.readObject();
    reader.readI32();    // The source text
    Object* child = reader.readObject();
    reader.readI32();    // The C++ text
    reader.skip(3 * 4);
    reader.skip(reader.readI32());    // The code

    switch (s.kind) {
    case FieldKind::Function: {
        auto& function = static_cast<Function&>(s);
        function.nativeIndex = reader.readU16();
        function.precedence = reader.readU8();
        function.flags = reader.readU32();
        if (licensee >= 24) {
            reader.readU32();
        }
        if (function.flags & FUNCTION_NET) {
            reader.readU16();
        }
        function.friendlyName = reader.readName();
        break;
    }
    case FieldKind::State:
    case FieldKind::Class: {
        reader.readU32();
        reader.readU16();
        s.flags = reader.readU32();
        for (std::int32_t i = reader.readCount(12); i > 0; --i) {    // Functions by name
            reader.readName();
            reader.readI32();
        }
        if (s.kind == FieldKind::Class) {
            readClass(reader, static_cast<Class&>(s), licensee);
        }
        break;
    }
    default:
        s.flags = reader.readU32();
        s.defaultsStart = reader.position();
        s.defaultsEnd = reader.end();
        reader.skip(std::int64_t(reader.remaining()));
        break;
    }

    while (child) {
        if (s.children.size() > s.object->package->exports().size()) {
            throw PackageError("its members are in a circle");
        }
        s.children.push_back(decodeField(child, depth + 1));
        child = s.children.back()->next;
    }
}

std::unique_ptr<Field> makeField(Object* object) {
    const std::string& type = object->className;
    if (type == "Const") { return std::make_unique<Const>(object); }
    if (type == "Enum") { return std::make_unique<Enum>(object); }
    if (type == "ScriptStruct") { return std::make_unique<Struct>(object); }
    if (type == "Function") { return std::make_unique<Function>(object); }
    if (type == "State") { return std::make_unique<State>(object); }
    if (type == "Class") { return std::make_unique<Class>(object); }
    return std::make_unique<Property>(object);
}

std::unique_ptr<Field> decodeField(Object* object, int depth) {
    if (depth > MAX_DEPTH) {
        throw PackageError("it contains itself");
    }
    Reader reader = object->reader();
    const int licensee = object->package->licensee();
    reader.readI32();    // Net index
    if (object->className != "Class") {
        const std::string name = reader.readName();
        if (name != "None") {
            throw PackageError("unexpected property " + name);
        }
    }
    std::unique_ptr<Field> field = makeField(object);
    field->next = reader.readObject();
    switch (field->kind) {
    case FieldKind::Const:
        static_cast<Const&>(*field).value = reader.readText();
        break;
    case FieldKind::Enum:
        static_cast<Enum&>(*field).values = reader.readNames();
        break;
    case FieldKind::Property:
        readProperty(reader, static_cast<Property&>(*field), licensee, depth);
        break;
    default:
        readStruct(reader, static_cast<Struct&>(*field), licensee, depth);
        break;
    }
    if (reader.remaining() > 0) {
        throw PackageError(std::to_string(reader.remaining()) + " bytes left over");
    }
    return field;
}

}

Type typeOf(std::string_view className) {
    static const std::map<std::string_view, Type> types = {
        { "ArrayProperty", Type::Array },
        { "BoolProperty", Type::Bool },
        { "ByteProperty", Type::Byte },
        { "ClassProperty", Type::Class },
        { "ComponentProperty", Type::Component },
        { "DelegateProperty", Type::Delegate },
        { "FloatProperty", Type::Float },
        { "IntProperty", Type::Int },
        { "InterfaceProperty", Type::Interface },
        { "MapProperty", Type::Map },
        { "NameProperty", Type::Name },
        { "ObjectProperty", Type::Object },
        { "QWordProperty", Type::QWord },
        { "StrProperty", Type::String },
        { "StructProperty", Type::Struct },
    };
    const auto found = types.find(className);
    return found == types.end() ? Type::Unknown : found->second;
}

bool isObjectType(Type type) {
    return type == Type::Object || type == Type::Component || type == Type::Class || type == Type::Interface;
}

bool isMadeByCompiler(std::string_view name) {
    if (!startsWith(name, "__") || !isWord(name)) {
        return false;
    }
    for (const std::string_view end : { "__ChangeNotify", "__ChangeNotifyFunc" }) {
        if (endsWith(name, end) && name.size() > 2 + end.size()) {
            return true;
        }
    }
    const std::size_t number = name.rfind("_0x");
    if (number == std::string_view::npos || number < 3) {
        return false;
    }
    const std::string_view digits = name.substr(number + 3);
    return !digits.empty() && digits.find_first_not_of("0123456789abcdefABCDEF") == std::string_view::npos;
}

bool isField(const Object& object) {
    static const std::vector<std::string> types = { "Const", "Enum", "ScriptStruct", "Function", "State", "Class" };
    return !object.isImport() && object.size > 0
        && (typeOf(object.className) != Type::Unknown || std::find(types.begin(), types.end(), object.className) != types.end());
}

std::unique_ptr<Field> decode(Object* object) {
    return decodeField(object, 0);
}

}
