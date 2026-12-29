#pragma once

#include "OrderedMap.hpp"
#include "World.hpp"

#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dummygen {

// What UDK's own packages have, and which of the game's classes have to be written for the rest to compile.
//
// Packages that UDK does not have are written completely. Of the ones it does have (Core, Engine, GFxUI),
// only what the others need and UDK lacks: new classes, and new enums and structs in a class that is
// called _Types_<Package>.
//
// Dropped classes count as missing, so what refers to them becomes a comment. Two things survive: classes
// that others are based on, and the enums and structs that others need, which move to _Types_<Package>.
class Target {
public:
    // The dropped names are in lower case
    Target(World& game, World& udk, const std::unordered_set<std::string>& dropped);

    World& game() { return mGame; }
    World& udk() { return mUdk; }

    // By their keys
    const OrderedMap<Class*>& written() const { return mWritten; }
    const OrderedMap<Class*>& filtered() const { return mFiltered; }
    const OrderedMap<Field*>& moved() const { return mMoved; }

    const std::vector<std::string>& keptParents() const { return mKeptParents; }          // Dropped, but others need them
    const std::vector<std::string>& elsewhere() const { return mElsewhere; }              // UDK has them in another package
    const std::vector<std::string>& untangled() const { return mUntangled; }              // What untangle() did
    const OrderedMap<std::string>& unreadable() const { return mUnreadable; }             // Needed, but cannot be written
    std::vector<std::pair<std::string, std::string>> orphans() const;                     // Written classes without their parent
    std::vector<std::pair<std::string, std::string>> lostParents();                       // Written classes whose parent cannot be read
    std::vector<std::vector<std::string>> circles();                                      // Classes that need each other to compile

    bool isMoved(const Field& field) const { return mMoved.contains(field.object->key); }
    bool isFiltered(const std::string& name) const;

    // Whether a class, enum or struct exists once everything is compiled
    bool has(const Object* object) const;
    bool hasDelegate(Object* object, std::vector<std::string> seen = {});
    bool hasValue(Object* enumeration, const std::string& value);
    bool hasAsset(const Object* object) const;

    // UDK's version of something if it has one, otherwise the game's
    Field* field(Object* object);
    Object* elsewhereInUdk(const Object* object) const;    // UDK can have an enum or struct in another class
    std::vector<Struct*> chain(Struct* s);
    Property* member(Struct* s, const std::string& name);

    bool canImplement(Class* c, Object* interfaceClass);
    std::string scope(const Struct* s, Class* c);    // What goes in front of the parent of a struct
    std::string typesName(const std::string& package) const;
    std::vector<Struct*> ordered(const std::vector<Struct*>& structs);    // Those that others contain come first

    // Classes of the same package that UDK has to read first, for their enums, structs or delegates
    std::vector<std::string> dependencies(Class* c);
    std::vector<std::string> dependenciesOfTypes(const std::string& package, const std::vector<Field*>& types);

private:
    using Uses = OrderedMap<std::vector<Object*>>;    // By class in lower case. Without objects, it is only for delegates

    void collect(const std::unordered_set<std::string>& dropped);
    std::vector<Class*> add(Object* object);
    Field* read(Object* object);
    void removeEmptyStructs();

    bool isUsable(const Property& property, const std::vector<std::string>& seen);
    static std::vector<Object*> typesOf(const Property& property);
    static std::vector<Object*> typesOf(const Struct& s, bool withDelegates = true);

    std::vector<std::string> untangle();
    void moveWithTypes(Field* field);
    Uses uses(Class* c, const std::string& package, const std::vector<Field*>& types);

    World& mGame;
    World& mUdk;
    std::unordered_map<std::string, Object*> mUdkNames;       // Classes, enums and structs by kind and name
    std::unordered_set<std::string> mUdkAssets;               // Packages that UDK's scripts refer to
    std::unordered_set<std::string> mUdkIntrinsic;            // Classes that only exist in C++
    OrderedMap<Class*> mWritten;
    OrderedMap<Class*> mFiltered;
    OrderedMap<Field*> mMoved;
    std::unordered_set<std::string> mFilteredNames;
    std::set<std::pair<std::string, std::string>> mLoose;    // Only for a delegate, so the order is not declared
    std::unordered_map<std::string, std::string> mTitles;
    std::vector<std::string> mKeptParents;
    std::vector<std::string> mElsewhere;
    std::vector<std::string> mUntangled;
    OrderedMap<std::string> mUnreadable;
};

}
