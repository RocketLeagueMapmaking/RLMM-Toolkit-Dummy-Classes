#pragma once

#include "OrderedMap.hpp"
#include "Package.hpp"
#include "Script.hpp"
#include "Value.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dummygen {

using Tags = std::vector<std::pair<std::string, std::string>>;
using Comments = std::unordered_map<std::string, Tags>;    // By the key of an object

// Several packages together: finds what they refer to in each other, and reads default values.
//
// Fields are decoded when they are first needed. What cannot be read is noted in errors(), and treated
// as if it did not exist.
class World {
public:
    explicit World(std::vector<std::unique_ptr<Package>> packages);

    // Where to look for objects that these packages do not have
    void setFallback(World* fallback) { mFallback = fallback; }

    // Treats classes as if they did not exist, with everything in them. By their keys, such as engine.actor
    void ignore(const std::unordered_set<std::string>& classes);

    const std::vector<std::unique_ptr<Package>>& packages() const { return mPackages; }
    bool hasPackage(const std::string& lowerTitle) const { return mPackagesByTitle.count(lowerTitle) > 0; }
    bool owns(const Package* package) const;

    Object* find(const std::string& key) const;
    Object* resolve(Object* object) const;    // The export that an import stands for, or null

    Field* field(Object* object);
    template <typename T>
    T* fieldAs(Object* object) { return as<T>(field(object)); }

    std::vector<Class*> classes(Package& package);
    Class* classNamed(const std::string& name);
    std::vector<Struct*> chain(Struct* s);    // It and what it is based on, itself first
    bool isA(Struct* s, const std::string& name);
    Property* member(Struct* s, const std::string& name);    // Of it or of what it is based on

    // Only packages that were not cooked have these. The tag ToolTip is the comment.
    void addCommentsTo(Comments& comments);

    const std::vector<Object*>& inside(Object* object);    // The exports that belong to this one

    // The values that an object stores: those that differ from its archetype
    const Values& defaults(Object* object);
    const Values& classDefaults(Class* c);      // With everything that it inherits
    const Values& structDefaults(Struct* s);    // Those that are not zero or empty

    const OrderedMap<std::string>& errors() const { return mErrors; }

private:
    void remember(Field* field);
    Struct* structNamed(const std::string& name);

    Values readDefaults(Object* object);
    Values readTagged(Reader& reader, Struct* s, int depth);
    Value readValue(Reader& reader, const Property* property, Type type, bool isTagged, const std::string& tag, int depth);
    Value readStruct(Reader& reader, const Property* property, bool isTagged, const std::string& tag, int depth);
    Value readArray(Reader& reader, const Property* property, int depth);

    std::vector<std::unique_ptr<Package>> mPackages;
    std::unordered_map<std::string, Package*> mPackagesByTitle;
    std::unordered_map<std::string, Object*> mObjects;
    World* mFallback = nullptr;

    std::vector<std::unique_ptr<Field>> mDecoded;
    std::unordered_map<const Object*, Field*> mFields;    // Null for what cannot be read
    std::unordered_map<const Struct*, std::unordered_map<std::string, Property*>> mMembers;
    std::unordered_map<const Object*, std::vector<Object*>> mInside;
    std::unordered_map<std::string, Object*> mStructsByName;
    std::unordered_map<std::string, Class*> mClassesByName;
    std::unordered_map<const Object*, Values> mDefaults;
    std::unordered_map<const Struct*, Values> mInheritedDefaults;
    OrderedMap<std::string> mErrors;
    int mValueCount = 0;    // Of the object that is read
};

}
