#pragma once

#include "OrderedMap.hpp"

#include <string>
#include <string_view>

namespace dummygen {

// Which of the game's classes are wanted. Classes that others are based on are written anyway, because UDK
// cannot compile the others without them.
class ClassFilter {
public:
    // All classes
    ClassFilter() = default;

    // Only these, one name per line
    static ClassFilter onlyThese(std::string_view names);

    // A checklist: a .csv file with the columns Extraneous and Class. Any mark in Extraneous leaves out the
    // class. Classes that are not in the list are kept, because they are probably new in the game. The
    // other columns are for people, except for the reason, which goes into the report.
    //
    // Throws a PackageError if the columns are not there.
    static ClassFilter fromChecklist(std::string_view csv);

    bool isEmpty() const { return !mOnlyListed && mDropped.empty(); }    // Whether it keeps everything
    bool drops(const std::string& name) const;
    bool isListed(const std::string& name) const;
    bool keepsUnlisted() const { return !mOnlyListed; }
    std::string reason(const std::string& name) const;

    const OrderedMap<std::string>& listed() const { return mListed; }    // Names by the name in lower case
    std::size_t droppedCount() const { return mDropped.size(); }

private:
    OrderedMap<std::string> mListed;
    OrderedMap<std::string> mDropped;    // Reasons, also by the name in lower case
    bool mOnlyListed = false;
};

}
