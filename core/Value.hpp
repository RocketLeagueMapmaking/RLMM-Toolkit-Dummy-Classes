#pragma once

#include "Package.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace dummygen {

class Values;

// The default value of a variable.
struct Value {
    enum class Kind {
        None,       // No object
        Bool,
        Int,        // Also bytes without an enum
        QWord,
        Float,
        Text,
        Name,
        Enum,       // The name of a value of an enum
        Object,
        List,       // A dynamic array
        Struct,     // Also callbacks, with the names Object and Function
        Unknown     // Something of a type that is not in the packages. The text says why
    };

    static Value ofBool(bool value);
    static Value ofInt(std::int64_t value);
    static Value ofQWord(std::uint64_t value);
    static Value ofFloat(float value);
    static Value ofText(Kind kind, std::string text);
    static Value ofObject(Object* object);    // None without one
    static Value ofList(std::vector<Value> list);
    static Value ofStruct(Values values);

    bool is(Kind other) const { return kind == other; }
    bool isEmpty() const;    // Zero, false, an empty text and so on

    Kind kind = Kind::None;
    std::int64_t integer = 0;                      // Of Bool, Int and QWord
    float number = 0;
    std::string text;                              // Of Text, Name, Enum and Unknown
    Object* object = nullptr;
    std::shared_ptr<const std::vector<Value>> list;
    std::shared_ptr<const Values> fields;          // Of Struct
};

// The values of an object or a struct, in the order of the package. Elements of a static array are
// values of their own, with the same name and an index.
class Values {
public:
    struct Entry {
        std::string name;
        int index = 0;
        Value value;
    };

    const Value* find(const std::string& name, int index) const;
    void set(const std::string& name, int index, Value value);
    void setAll(const Values& other);

    bool empty() const { return mEntries.empty(); }
    auto begin() const { return mEntries.begin(); }
    auto end() const { return mEntries.end(); }

private:
    std::vector<Entry> mEntries;
};

// Whether a value is the inherited one, which can be null. Objects inside of others are copied for each
// class, so a copy counts as the same.
bool isSame(const Value& value, const Value* inherited);

// What a value of this kind is when nothing sets it
Value zeroOf(const Value& value);

}
