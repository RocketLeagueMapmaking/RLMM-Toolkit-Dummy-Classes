#include "Package.hpp"

#include "Text.hpp"

#include <cstring>
#include <fstream>

namespace dummygen {

namespace {

const std::uint32_t PACKAGE_TAG = 0x9E2A83C1;
const std::string_view DECRYPTED_SUFFIX = "_decrypted";
const int MAX_DEPTH = 64;    // Of objects in objects. Real ones have less than 10

std::string hex(std::size_t value) {
    const char* const digits = "0123456789ABCDEF";
    std::string out;
    do {
        out.insert(out.begin(), digits[value % 16]);
        value /= 16;
    } while (value > 0);
    return "0x" + out;
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        throw PackageError("could not be opened");
    }
    std::string data(std::size_t(file.tellg()), '\0');
    file.seekg(0);
    file.read(data.data(), std::streamsize(data.size()));
    if (!file) {
        throw PackageError("could not be read");
    }
    return data;
}

}

// Not path.string(), which throws for characters that are not in the code page of the user.
std::string toText(const std::filesystem::path& path) {
    std::string text;
    for (const auto c : path.u32string()) {
        text += c < 0x100 ? char(c) : '?';
    }
    return text;
}

// ---------- objects ----------

Object* Object::outer() const { return package->object(outerIndex); }
Object* Object::classObject() const { return package->object(classIndex); }
Object* Object::super() const { return package->object(superIndex); }
Object* Object::archetype() const { return package->object(archetypeIndex); }

Object* Object::namesake() const {
    Object* base = archetype();
    return base && base != this && base->name == name ? base : nullptr;
}

bool Object::isInDefault() const {
    for (const Object* object = this; object; object = object->outer()) {
        if (object->flags & OBJECT_CLASS_DEFAULT) {
            return true;
        }
    }
    return false;
}

Reader Object::reader() const {
    if (isImport()) {
        throw PackageError(path + " is not in this package");
    }
    return Reader(*package, offset, offset + size);
}

// ---------- packages ----------

Package::Package(std::string data, std::string title) :
    mData(std::move(data)),
    mTitle(std::move(title))
{
    Reader reader(*this, 0, mData.size());
    if (mData.size() < 64 || reader.readU32() != PACKAGE_TAG) {
        throw PackageError("not an Unreal package, or still encrypted");
    }
    reader.readU16();    // Version
    mLicensee = reader.readU16();
    reader.readI32();
    reader.readText();
    mFlags = reader.readU32();
    const std::int32_t nameCount = reader.readI32();
    const std::int32_t nameOffset = reader.readI32();
    const std::int32_t exportCount = reader.readI32();
    const std::int32_t exportOffset = reader.readI32();
    const std::int32_t importCount = reader.readI32();
    const std::int32_t importOffset = reader.readI32();
    reader.skip(5 * 4 + 16);    // Other tables, and the GUID
    reader.skip(12 * std::int64_t(reader.readCount(12)));    // Generations
    reader.skip(3 * 4);    // Versions of the engine and the cooker, and how it is compressed
    if (reader.readI32() != 0) {
        throw PackageError("still compressed");
    }
    // The rest of the header is not needed, and differs in cooked packages

    reader.seek(nameOffset);
    try {
        for (std::int32_t i = 0; i < nameCount; ++i) {
            mNames.push_back(reader.readText());
            reader.skip(8);
        }
    }
    catch (const PackageError&) {
        throw PackageError("still encrypted, its names cannot be read");
    }

    reader.seek(importOffset);
    readImports(reader, importCount);
    reader.seek(exportOffset);
    readExports(reader, exportCount);

    for (Object& object : mExports) {
        const Object* type = object.classObject();
        object.className = type ? type->name : "Class";
    }
    for (std::vector<Object>* table : { &mImports, &mExports }) {
        for (Object& object : *table) {
            setPath(object);
        }
    }
}

std::string Package::titleOf(const std::filesystem::path& path) {
    std::string title = toText(path.stem());
    if (endsWith(lower(title), DECRYPTED_SUFFIX)) {
        title.resize(title.size() - DECRYPTED_SUFFIX.size());
    }
    return title;
}

std::unique_ptr<Package> Package::load(const std::filesystem::path& path) {
    const std::string title = titleOf(path);
    try {
        return std::make_unique<Package>(readFile(path), title);
    }
    catch (const PackageError& e) {
        throw PackageError(title + ": " + e.what());
    }
}

void Package::readImports(Reader& reader, std::int32_t count) {
    if (count < 0 || std::size_t(count) > reader.remaining() / 28) {
        throw PackageError("impossible number of imports");
    }
    mImports.resize(std::size_t(count));    // Objects never move, so pointers to them stay valid
    for (std::int32_t i = 0; i < count; ++i) {
        Object& object = mImports[std::size_t(i)];
        object.package = this;
        object.index = -i - 1;
        reader.readName();    // The package of its class
        object.className = reader.readName();
        object.outerIndex = reader.readI32();
        object.name = reader.readName();
    }
}

void Package::readExports(Reader& reader, std::int32_t count) {
    if (count < 0 || std::size_t(count) > reader.remaining() / 68) {
        throw PackageError("impossible number of exports");
    }
    mExports.resize(std::size_t(count));
    for (std::int32_t i = 0; i < count; ++i) {
        Object& object = mExports[std::size_t(i)];
        object.package = this;
        object.index = i + 1;
        object.classIndex = reader.readI32();
        object.superIndex = reader.readI32();
        object.outerIndex = reader.readI32();
        object.name = reader.readName();
        object.archetypeIndex = reader.readI32();
        object.flags = reader.readU64();
        const std::int32_t size = reader.readI32();
        const std::int64_t offset = mLicensee >= 22 ? std::int64_t(reader.readU64()) : reader.readI32();
        reader.readU32();
        reader.skip(4 * std::int64_t(reader.readCount(4)));
        reader.skip(20);
        if (size < 0 || offset < 0 || offset > std::int64_t(mData.size()) || size > std::int64_t(mData.size()) - offset) {
            throw PackageError(object.name + " lies outside of the file");
        }
        object.size = std::size_t(size);
        object.offset = std::size_t(offset);
    }
}

void Package::setPath(Object& object) {
    int depth = 0;
    for (const Object* o = &object; o; o = o->outer()) {
        object.path = object.path.empty() ? o->name : o->name + "." + object.path;
        if (++depth > MAX_DEPTH) {
            throw PackageError(object.name + " is inside of itself");
        }
    }
    // Not decided by the outermost object: Rocket League's TAGame has an export for the package Engine, and
    // its imports from Engine are inside of that
    if (!object.isImport()) {
        object.path = mTitle + "." + object.path;
    }
    object.key = lower(object.path);
}

std::string Package::name(std::int32_t index, std::int32_t number) const {
    if (index < 0 || std::size_t(index) >= mNames.size() || number < 0) {
        throw PackageError("name " + std::to_string(index) + " doesn't exist");
    }
    const std::string& name = mNames[std::size_t(index)];
    return number > 0 ? name + "_" + std::to_string(number - 1) : name;
}

Object* Package::object(std::int32_t index) {
    if (index == 0) {
        return nullptr;
    }
    std::vector<Object>& table = index > 0 ? mExports : mImports;
    const std::size_t position = std::size_t(index > 0 ? std::int64_t(index) : -std::int64_t(index)) - 1;
    if (position >= table.size()) {
        throw PackageError("object " + std::to_string(index) + " doesn't exist");
    }
    return &table[position];
}

// ---------- reading ----------

Reader::Reader(Package& package, std::size_t start, std::size_t end) :
    mPackage(package),
    mPosition(start),
    mEnd(end)
{
}

std::uint64_t Reader::read(std::size_t size) {
    if (size > remaining()) {
        throw PackageError("reading past the end at " + hex(mPosition));
    }
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; ++i) {
        value |= std::uint64_t(static_cast<unsigned char>(mPackage.data()[mPosition + i])) << (8 * i);
    }
    mPosition += size;
    return value;
}

std::uint8_t Reader::readU8() { return std::uint8_t(read(1)); }
std::uint16_t Reader::readU16() { return std::uint16_t(read(2)); }
std::int32_t Reader::readI32() { return std::int32_t(std::uint32_t(read(4))); }
std::uint32_t Reader::readU32() { return std::uint32_t(read(4)); }
std::uint64_t Reader::readU64() { return read(8); }

float Reader::readFloat() {
    const std::uint32_t bits = readU32();
    float value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

void Reader::skip(std::int64_t size) {
    if (size < 0 || std::uint64_t(size) > remaining()) {
        throw PackageError("skipping " + std::to_string(size) + " bytes at " + hex(mPosition));
    }
    mPosition += std::size_t(size);
}

void Reader::seek(std::int64_t position) {
    if (position < 0 || std::uint64_t(position) > mEnd) {
        throw PackageError("a table lies outside of the file");
    }
    mPosition = std::size_t(position);
}

std::int32_t Reader::readCount(std::size_t elementSize) {
    const std::int32_t count = readI32();
    if (count < 0 || std::uint64_t(count) * elementSize > remaining()) {
        throw PackageError("impossible count " + std::to_string(count) + " at " + hex(mPosition - 4));
    }
    return count;
}

// Text is either Latin-1 or, with a negative length, UTF-16. Both end with a zero.
std::string Reader::readText() {
    const std::int64_t length = readI32();
    const std::size_t start = mPosition;
    if (length >= 0) {
        skip(length);
        return mPackage.data().substr(start, length > 0 ? std::size_t(length - 1) : 0);
    }
    skip(-2 * length);
    std::string out;
    for (std::size_t i = start; i + 3 < mPosition; i += 2) {
        const auto low = static_cast<unsigned char>(mPackage.data()[i]);
        const auto high = static_cast<unsigned char>(mPackage.data()[i + 1]);
        if (high < 0xDC || high > 0xDF) {    // The second half of a character that takes two
            out += high == 0 ? char(low) : '?';
        }
    }
    return out;
}

std::string Reader::readName() {
    const std::int32_t index = readI32();
    return mPackage.name(index, readI32());
}

Object* Reader::readObject() {
    return mPackage.object(readI32());
}

std::vector<std::string> Reader::readNames() {
    std::vector<std::string> names(std::size_t(readCount(8)));
    for (std::string& name : names) {
        name = readName();
    }
    return names;
}

}
