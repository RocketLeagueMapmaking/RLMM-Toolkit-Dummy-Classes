#include "PackageCheck.hpp"

#include <cstdint>
#include <fstream>
#include <vector>

namespace dummygen {

namespace {

const std::uint32_t PACKAGE_TAG = 0x9E2A83C1;
const int LARGE_OFFSETS_VERSION = 22;    // Offsets have 64 bits from this licensee version on
const int MAX_NAME_LENGTH = 1024;
const std::size_t BUFFER_SIZE = 1 << 20;

// Reads numbers from a file. After the first one that is not there, everything is 0 and isGood() is false.
class FileReader {
public:
    explicit FileReader(const std::filesystem::path& path) :
        mBuffer(BUFFER_SIZE)
    {
        mFile.rdbuf()->pubsetbuf(mBuffer.data(), std::streamsize(mBuffer.size()));
        mFile.open(path, std::ios::binary | std::ios::ate);
        mSize = mFile ? std::int64_t(mFile.tellg()) : 0;
        seek(0);
    }

    bool isGood() const { return bool(mFile); }
    std::int64_t size() const { return mSize; }

    std::uint64_t read(int size) {
        unsigned char bytes[8] = {};
        if (!mFile.read(reinterpret_cast<char*>(bytes), size)) {
            return 0;
        }
        std::uint64_t value = 0;
        for (int i = 0; i < size; ++i) {
            value |= std::uint64_t(bytes[i]) << (8 * i);
        }
        return value;
    }

    std::int32_t readI32() { return std::int32_t(std::uint32_t(read(4))); }

    void skip(std::int64_t size) {
        if (size < 0 || size > mSize) {
            mFile.setstate(std::ios::failbit);
        }
        else if (size > 0) {
            mFile.ignore(std::streamsize(size));
            if (mFile.gcount() != size) {
                mFile.setstate(std::ios::failbit);
            }
        }
    }

    void seek(std::int64_t position) {
        if (position < 0 || position > mSize) {
            mFile.setstate(std::ios::failbit);
        }
        mFile.seekg(position);
    }

private:
    std::vector<char> mBuffer;    // Has to be there longer than the file
    std::ifstream mFile;
    std::int64_t mSize = 0;
};

// Names end with a zero, which encrypted data only has there by chance.
bool skipName(FileReader& file) {
    const std::int64_t length = file.readI32();
    if (length > MAX_NAME_LENGTH || length < -MAX_NAME_LENGTH) {
        return false;
    }
    bool isEnded = true;
    if (length > 0) {
        file.skip(length - 1);
        isEnded = file.read(1) == 0;
    }
    else if (length < 0) {
        file.skip(2 * (-length - 1));    // UTF-16
        isEnded = file.read(2) == 0;
    }
    file.skip(8);
    return isEnded && file.isGood();
}

}

PackageState checkPackage(const std::filesystem::path& path) {
    FileReader file(path);
    if (std::uint32_t(file.read(4)) != PACKAGE_TAG) {
        return PackageState::Damaged;
    }
    file.read(2);
    const int licensee = int(file.read(2));
    file.skip(4);
    const std::int64_t folderLength = file.readI32();
    file.skip(folderLength >= 0 ? folderLength : -2 * folderLength);
    file.skip(4);
    const std::int32_t nameCount = file.readI32();
    const std::int32_t nameOffset = file.readI32();
    const std::int32_t exportCount = file.readI32();
    const std::int32_t exportOffset = file.readI32();
    file.skip(7 * 4 + 16);    // Imports and other tables, and the GUID
    file.skip(12 * std::int64_t(file.readI32()));
    // How it is compressed is not enough to tell, because it stays there when Rocket League's packages
    // are decompressed. Only other packages list their compressed chunks right after it
    file.skip(3 * 4);
    const bool hasChunks = file.readI32() != 0;
    if (!file.isGood() || nameCount <= 0 || exportCount < 0) {
        return PackageState::Damaged;
    }
    if (hasChunks) {
        return PackageState::Compressed;
    }

    file.seek(nameOffset);
    if (!file.isGood()) {
        return PackageState::Damaged;
    }
    for (std::int32_t i = 0; i < nameCount; ++i) {
        if (!skipName(file)) {
            return PackageState::Encrypted;
        }
    }

    // The tables have the positions of the decompressed objects, so a compressed file is too short for them
    file.seek(exportOffset);
    for (std::int32_t i = 0; i < exportCount && file.isGood(); ++i) {
        file.skip(4 * 4 + 4 + 4 + 8);    // Class, parent, outer, name, archetype and flags
        const std::int64_t size = file.readI32();
        const std::int64_t offset = licensee >= LARGE_OFFSETS_VERSION ? std::int64_t(file.read(8)) : file.readI32();
        file.skip(4);
        file.skip(4 * std::int64_t(file.readI32()));
        file.skip(20);
        if (file.isGood() && (size < 0 || offset < 0 || offset > file.size() - size)) {
            return size < 0 || offset < 0 ? PackageState::Damaged : PackageState::Compressed;
        }
    }
    return file.isGood() ? PackageState::Ready : PackageState::Damaged;
}

}
