#pragma once

#include "Package.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dummygen {

// What a package says about its classes. The code of functions is skipped by its size and never decoded.

enum class FieldKind { Const, Enum, Property, Struct, Function, State, Class };

struct Field {
    Field(FieldKind kind, Object* object) : kind(kind), object(object) {}
    virtual ~Field() = default;

    const std::string& name() const { return object->name; }

    const FieldKind kind;
    Object* const object;
    Object* next = nullptr;
};

struct Const : Field {
    static constexpr FieldKind KIND = FieldKind::Const;
    explicit Const(Object* object) : Field(KIND, object) {}

    std::string value;
};

struct Enum : Field {
    static constexpr FieldKind KIND = FieldKind::Enum;
    explicit Enum(Object* object) : Field(KIND, object) {}

    std::vector<std::string> values;
};

enum class Type { Array, Bool, Byte, Class, Component, Delegate, Float, Int, Interface, Map, Name, Object, QWord, String, Struct, Unknown };

// The type that is called ArrayProperty, BoolProperty and so on in packages
Type typeOf(std::string_view className);
bool isObjectType(Type type);

constexpr std::uint64_t PROPERTY_EDIT = 0x1;
constexpr std::uint64_t PROPERTY_REPLICATED = 0x20;
constexpr std::uint64_t PROPERTY_PARAMETER = 0x80;
constexpr std::uint64_t PROPERTY_RETURN = 0x400;
constexpr std::uint64_t PROPERTY_COERCE = 0x800;
constexpr std::uint64_t PROPERTY_NATIVE = 0x1000;
constexpr std::uint64_t PROPERTY_TRANSIENT = 0x2000;
constexpr std::uint64_t PROPERTY_CONFIG = 0x4000;
constexpr std::uint64_t PROPERTY_LOCALIZED = 0x8000;

struct Property : Field {
    static constexpr FieldKind KIND = FieldKind::Property;
    explicit Property(Object* object) : Field(KIND, object), type(typeOf(object->className)) {}

    Type type;
    int size = 1;                           // Of a static array
    std::uint64_t flags = 0;
    std::string category = "None";
    Object* sizeEnum = nullptr;             // An enum that names the elements of a static array
    Object* reference = nullptr;            // The class, struct, enum or function that it needs
    Object* metaClass = nullptr;            // Of class<...>
    std::unique_ptr<Property> inner;        // Of an array
};

// Also the base of functions, states and classes.
struct Struct : Field {
    static constexpr FieldKind KIND = FieldKind::Struct;
    explicit Struct(Object* object, FieldKind kind = KIND) : Field(kind, object) {}

    // The children of exactly this kind, in the order of the package
    template <typename T>
    std::vector<T*> all() const {
        std::vector<T*> found;
        for (const std::unique_ptr<Field>& child : children) {
            if (child->kind == T::KIND) {
                found.push_back(static_cast<T*>(child.get()));
            }
        }
        return found;
    }

    template <typename T>
    std::vector<T*> allReversed() const {
        const std::vector<T*> found = all<T>();
        return { found.rbegin(), found.rend() };
    }

    Object* super = nullptr;
    std::vector<std::unique_ptr<Field>> children;
    std::uint32_t flags = 0;
    std::size_t defaultsStart = 0;    // Where the default values of a struct are
    std::size_t defaultsEnd = 0;
};

constexpr std::uint32_t FUNCTION_ITERATOR = 0x4;
constexpr std::uint32_t FUNCTION_LATENT = 0x8;
constexpr std::uint32_t FUNCTION_PREOPERATOR = 0x10;
constexpr std::uint32_t FUNCTION_NET = 0x40;
constexpr std::uint32_t FUNCTION_RELIABLE = 0x80;
constexpr std::uint32_t FUNCTION_NATIVE = 0x400;
constexpr std::uint32_t FUNCTION_EVENT = 0x800;
constexpr std::uint32_t FUNCTION_OPERATOR = 0x1000;
constexpr std::uint32_t FUNCTION_STATIC = 0x2000;
constexpr std::uint32_t FUNCTION_DELEGATE = 0x100000;
constexpr std::uint32_t FUNCTION_SERVER = 0x200000;
constexpr std::uint32_t FUNCTION_CLIENT = 0x1000000;

struct Function : Struct {
    static constexpr FieldKind KIND = FieldKind::Function;
    explicit Function(Object* object) : Struct(object, KIND) {}

    int nativeIndex = 0;
    int precedence = 0;
    std::string friendlyName;
};

struct State : Struct {
    static constexpr FieldKind KIND = FieldKind::State;
    explicit State(Object* object, FieldKind kind = KIND) : Struct(object, kind) {}
};

constexpr std::uint32_t CLASS_CONFIG = 0x4;
constexpr std::uint32_t CLASS_PLACEABLE = 0x200;
constexpr std::uint32_t CLASS_INTERFACE = 0x4000;

struct Class : State {
    static constexpr FieldKind KIND = FieldKind::Class;
    explicit Class(Object* object) : State(object, KIND) {}

    Object* within = nullptr;
    std::string config = "None";
    std::vector<Object*> interfaces;
    std::vector<std::string> dontSort;
    std::vector<std::string> hide;
    std::vector<std::string> expand;
    std::vector<std::string> collapse;
    std::vector<std::string> groups;
    bool scriptOrder = false;
    std::string nativeName;
    Object* defaultObject = nullptr;
};

inline bool isStruct(const Field* field) {
    return field && field->kind >= FieldKind::Struct;
}

// The field as one of the types above, or null if it is something else
template <typename T>
T* as(Field* field) {
    return dynamic_cast<T*>(field);
}

// Rocket League's compiler adds classes, functions and variables of its own, such as __Car_TA__Init_0x1.
// UDK does not need them, and many of the names are longer than the 63 characters that it allows.
bool isMadeByCompiler(std::string_view name);

// Rocket League's packages have empty entries that call themselves classes. Those are not fields.
bool isField(const Object& object);

// Throws a PackageError if the export cannot be read.
std::unique_ptr<Field> decode(Object* object);

}
