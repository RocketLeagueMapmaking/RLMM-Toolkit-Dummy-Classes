#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dummygen {

// A file is damaged, encrypted, or in a format that is not known.
class PackageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Package;
class Reader;

// Like all text in here, this is Latin-1. Other characters become question marks.
std::string toText(const std::filesystem::path& path);

constexpr std::uint32_t PACKAGE_COOKED = 0x8;

constexpr std::uint64_t OBJECT_PUBLIC = 0x0000000400000000;
constexpr std::uint64_t OBJECT_CLASS_DEFAULT = 0x200;
constexpr std::uint64_t OBJECT_HAS_STACK = 0x0200000000000000;
constexpr std::uint64_t OBJECT_NATIVE = 0x0400000000000000;

// An import or an export of a package. The indices are how packages refer to objects: exports count
// up from 1, imports down from -1, and 0 is none.
struct Object {
    Package* package = nullptr;
    std::int32_t index = 0;
    std::string name;
    std::string className;
    std::string path;    // With the package in front, for imports and exports alike: Engine.Actor.Location
    std::string key;     // The path in lower case

    std::int32_t outerIndex = 0;

    // Only of exports
    std::int32_t classIndex = 0;    // 0 for a class
    std::int32_t superIndex = 0;
    std::int32_t archetypeIndex = 0;
    std::uint64_t flags = 0;
    std::size_t offset = 0;
    std::size_t size = 0;

    bool ignored = false;    // See World::ignore()

    Object* outer() const;
    Object* classObject() const;
    Object* super() const;
    Object* archetype() const;
    Object* namesake() const;    // The archetype if it has the same name, so this is a parent's object that was changed

    bool isImport() const { return index < 0; }
    bool isInDefault() const;    // Whether it belongs to the default values of a class

    Reader reader() const;
};

// Reads the tables of Unreal Engine 3 packages (.u, .upk): names, imports and exports.
//
// Works for UDK, and for Rocket League's packages after they were decrypted and decompressed. What Rocket
// League stores differently depends on the licensee version, which is 0 in UDK. The numbers are from
// UELib (https://github.com/EliotVU/Unreal-Library).
class Package {
public:
    Package(std::string data, std::string title);
    Package(const Package&) = delete;
    Package& operator=(const Package&) = delete;

    // The name of a package is that of its file, without the _decrypted that tools add to it
    static std::unique_ptr<Package> load(const std::filesystem::path& path);
    static std::string titleOf(const std::filesystem::path& path);

    const std::string& data() const { return mData; }
    const std::string& title() const { return mTitle; }
    int licensee() const { return mLicensee; }
    bool isCooked() const { return (mFlags & PACKAGE_COOKED) != 0; }

    std::vector<Object>& imports() { return mImports; }
    std::vector<Object>& exports() { return mExports; }

    std::string name(std::int32_t index, std::int32_t number) const;
    Object* object(std::int32_t index);

private:
    void readImports(Reader& reader, std::int32_t count);
    void readExports(Reader& reader, std::int32_t count);
    void setPath(Object& object);

    std::string mData;
    std::string mTitle;
    int mLicensee = 0;
    std::uint32_t mFlags = 0;
    std::vector<std::string> mNames;
    std::vector<Object> mImports;
    std::vector<Object> mExports;
};

// A cursor over a part of a package. Throws a PackageError instead of leaving it.
class Reader {
public:
    Reader(Package& package, std::size_t start, std::size_t end);

    std::uint8_t readU8();
    std::uint16_t readU16();
    std::int32_t readI32();
    std::uint32_t readU32();
    std::uint64_t readU64();
    float readFloat();

    void skip(std::int64_t size);
    void seek(std::int64_t position);

    // The length of an array. Checked, so that a wrong layout fails here instead of in a huge loop
    std::int32_t readCount(std::size_t elementSize = 1);

    std::string readText();
    std::string readName();
    Object* readObject();
    std::vector<std::string> readNames();

    Package& package() const { return mPackage; }
    std::size_t position() const { return mPosition; }
    std::size_t end() const { return mEnd; }
    std::size_t remaining() const { return mEnd - mPosition; }

private:
    std::uint64_t read(std::size_t size);

    Package& mPackage;
    std::size_t mPosition;
    std::size_t mEnd;
};

}
