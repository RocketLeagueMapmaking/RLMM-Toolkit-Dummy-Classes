#pragma once

#include "OrderedMap.hpp"
#include "Target.hpp"
#include "World.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dummygen {

// Writes classes as UnrealScript: declarations and default values, never code. What UDK could not compile
// becomes a comment with the reason.
class Writer {
public:
    // The older worlds are packages that were not cooked, to take icons for the editor from. The game's
    // own packages have none.
    Writer(World& world, Target* target, const Comments& comments, std::vector<World*> older = {});

    std::string writeClass(Class* c);
    std::string writeTypes(const std::string& package, const std::vector<Field*>& types);    // A _Types_ class

    const OrderedMap<int>& leftOut() const { return mLeftOut; }    // How often there was each reason

    using LostSettings = std::vector<std::pair<std::string, std::string>>;    // Name and type
    const OrderedMap<LostSettings>& lostSettings() const { return mLostSettings; }    // Whose type is filtered out, by class

private:
    using Lines = std::vector<std::string>;
    struct Text {
        std::string text;
        std::string problem;    // Why UDK would not take it, or empty
    };

    std::string leaveOut(const std::string& reason);
    bool isMissing(const Object* object) const;
    std::string missingType(const Property& property);    // The first type that UDK does not have, or empty

    std::string header(Class* c);
    std::string comment(const Field& field, const std::string& indent = {}) const;
    std::string constant(const Const& c) const;
    std::string enumeration(const Enum& e, const std::string& indent = {}) const;
    std::string structure(Struct* s, Class* c);
    std::string function(Function* f, const std::string& owner, const std::string& indent = {});
    std::string state(State* s, const std::string& owner);

    std::string typeName(const Property& property, const std::string& owner) const;
    Lines modifiers(const Property& property) const;
    std::string variable(const Property& property, const std::string& owner, const std::string& indent = {});
    std::string inheritedFrom(Class* c, const Property& property);    // The parent that has the variable already
    std::string overriddenIn(Function* f);
    bool isInterface(Class* c);

    Lines defaultLines(Class* c, Object* object);
    Lines valueLines(const Values& values, Struct* type, Object* of, const Values& inherited, const std::string& indent, bool isPlain = false);
    std::string refusal(const Property* property, Struct* type, const std::string& name);
    std::string beyondEnd(const Property* property, int index);
    Text value(const Value& value, const Property* property, Object* of, bool isNew = false);
    Text fieldsValue(const Values& fields, const Property* property, Object* of, bool isNew);
    Text reference(Object* object, Object* of);
    bool isAbsent(Object* object);    // Whether UDK's version of a class does not have this object inside
    Lines subobject(Object* object, const std::string& indent);
    std::vector<std::pair<std::string, Lines>> icons(Class* c);

    World& mWorld;
    Target* mTarget;
    const Comments& mComments;
    std::vector<std::unique_ptr<Writer>> mOlder;
    OrderedMap<int> mLeftOut;
    OrderedMap<LostSettings> mLostSettings;
};

}
