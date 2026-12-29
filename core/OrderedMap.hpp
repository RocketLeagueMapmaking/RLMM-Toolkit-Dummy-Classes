#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dummygen {

// A map that keeps the order in which its entries were added. The order of the generated code and of
// the report depends on it.
template <typename T>
class OrderedMap {
public:
    using Entry = std::pair<std::string, T>;

    // Adds an empty value if there is none yet
    T& operator[](const std::string& key) {
        const auto [found, added] = mIndex.emplace(key, mEntries.size());
        if (added) {
            mEntries.emplace_back(key, T{});
        }
        return mEntries[found->second].second;
    }

    const T* find(const std::string& key) const {
        const auto found = mIndex.find(key);
        return found == mIndex.end() ? nullptr : &mEntries[found->second].second;
    }

    bool contains(const std::string& key) const { return mIndex.count(key) > 0; }

    void erase(const std::string& key) {
        const auto found = mIndex.find(key);
        if (found == mIndex.end()) {
            return;
        }
        const std::size_t position = found->second;
        mEntries.erase(mEntries.begin() + std::ptrdiff_t(position));
        mIndex.erase(found);
        for (auto& entry : mIndex) {
            if (entry.second > position) {
                --entry.second;
            }
        }
    }

    std::size_t size() const { return mEntries.size(); }
    bool empty() const { return mEntries.empty(); }
    auto begin() const { return mEntries.begin(); }
    auto end() const { return mEntries.end(); }

private:
    std::vector<Entry> mEntries;
    std::unordered_map<std::string, std::size_t> mIndex;
};

}
