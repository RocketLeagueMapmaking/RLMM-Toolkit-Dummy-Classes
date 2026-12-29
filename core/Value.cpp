#include "Value.hpp"

#include "Text.hpp"

#include <algorithm>

namespace dummygen {

namespace {

bool isEqual(const Value& a, const Value& b);

bool isEqual(const Values& a, const Values& b) {
    if (std::distance(a.begin(), a.end()) != std::distance(b.begin(), b.end())) {
        return false;
    }
    return std::all_of(a.begin(), a.end(), [&b](const Values::Entry& entry) {
        const Value* other = b.find(entry.name, entry.index);
        return other && isEqual(entry.value, *other);
        });
}

bool isEqual(const Value& a, const Value& b) {
    if (a.kind != b.kind) {
        return false;
    }
    switch (a.kind) {
    case Value::Kind::None:
        return true;
    case Value::Kind::Bool:
    case Value::Kind::Int:
    case Value::Kind::QWord:
        return a.integer == b.integer;
    case Value::Kind::Float:
        return a.number == b.number;
    case Value::Kind::Text:
    case Value::Kind::Name:
    case Value::Kind::Enum:
        return a.text == b.text;
    case Value::Kind::Object:
        return a.object == b.object;
    case Value::Kind::List:
        return std::equal(a.list->begin(), a.list->end(), b.list->begin(), b.list->end(),
            [](const Value& x, const Value& y) { return isEqual(x, y); });
    case Value::Kind::Struct:
        return isEqual(*a.fields, *b.fields);
    case Value::Kind::Unknown:
        return false;
    }
    return false;
}

}

Value Value::ofBool(bool value) {
    Value out;
    out.kind = Kind::Bool;
    out.integer = value ? 1 : 0;
    return out;
}

Value Value::ofInt(std::int64_t value) {
    Value out;
    out.kind = Kind::Int;
    out.integer = value;
    return out;
}

Value Value::ofQWord(std::uint64_t value) {
    Value out;
    out.kind = Kind::QWord;
    out.integer = std::int64_t(value);
    return out;
}

Value Value::ofFloat(float value) {
    Value out;
    out.kind = Kind::Float;
    out.number = value;
    return out;
}

Value Value::ofText(Kind kind, std::string text) {
    Value out;
    out.kind = kind;
    out.text = std::move(text);
    return out;
}

Value Value::ofObject(Object* object) {
    Value out;
    out.kind = object ? Kind::Object : Kind::None;
    out.object = object;
    return out;
}

Value Value::ofList(std::vector<Value> list) {
    Value out;
    out.kind = Kind::List;
    out.list = std::make_shared<const std::vector<Value>>(std::move(list));
    return out;
}

Value Value::ofStruct(Values values) {
    Value out;
    out.kind = Kind::Struct;
    out.fields = std::make_shared<const Values>(std::move(values));
    return out;
}

bool Value::isEmpty() const {
    switch (kind) {
    case Kind::None:
        return true;
    case Kind::Bool:
    case Kind::Int:
    case Kind::QWord:
        return integer == 0;
    case Kind::Float:
        return number == 0;
    case Kind::Text:
    case Kind::Name:
    case Kind::Enum:
        return text.empty();
    case Kind::List:
        return list->empty();
    case Kind::Struct:
        return fields->empty();
    default:
        return false;
    }
}

const Value* Values::find(const std::string& name, int index) const {
    for (const Entry& entry : mEntries) {
        if (entry.index == index && entry.name == name) {
            return &entry.value;
        }
    }
    return nullptr;
}

void Values::set(const std::string& name, int index, Value value) {
    for (Entry& entry : mEntries) {
        if (entry.index == index && entry.name == name) {
            entry.value = std::move(value);
            return;
        }
    }
    mEntries.push_back({ name, index, std::move(value) });
}

void Values::setAll(const Values& other) {
    for (const Entry& entry : other) {
        set(entry.name, entry.index, entry.value);
    }
}

bool isSame(const Value& value, const Value* inherited) {
    if (!inherited) {
        return value.is(Value::Kind::None);
    }
    if (value.is(Value::Kind::Object) && inherited->is(Value::Kind::Object)) {
        int depth = 0;
        for (const Object* object = value.object; object && depth < 1000; object = object->namesake(), ++depth) {
            if (object->key == inherited->object->key) {
                return true;
            }
        }
        return false;
    }
    if (value.is(Value::Kind::List) && inherited->is(Value::Kind::List)) {
        return std::equal(value.list->begin(), value.list->end(), inherited->list->begin(), inherited->list->end(),
            [](const Value& a, const Value& b) { return isSame(a, &b); });
    }
    return isEqual(value, *inherited);
}

Value zeroOf(const Value& value) {
    switch (value.kind) {
    case Value::Kind::Bool:
        return Value::ofBool(false);
    case Value::Kind::Int:
        return Value::ofInt(0);
    case Value::Kind::QWord:
        return Value::ofQWord(0);
    case Value::Kind::Float:
        return Value::ofFloat(0);
    case Value::Kind::Text:
        return Value::ofText(value.kind, "");
    case Value::Kind::Name:
        return Value::ofText(value.kind, "None");
    case Value::Kind::Enum:
        return endsWith(value.text, "_None") ? value : Value::ofText(value.kind, "");
    case Value::Kind::List:
        return Value::ofList({});
    case Value::Kind::Struct: {
        Values fields;
        for (const Values::Entry& entry : *value.fields) {
            fields.set(entry.name, entry.index, zeroOf(entry.value));
        }
        return Value::ofStruct(std::move(fields));
    }
    default:
        return {};
    }
}

}
