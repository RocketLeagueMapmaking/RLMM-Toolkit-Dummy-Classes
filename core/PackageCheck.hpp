#pragma once

#include <filesystem>

namespace dummygen {

enum class PackageState {
    Ready,         // Decrypted and decompressed
    Encrypted,     // Usually compressed as well, but that cannot be seen from outside
    Compressed,    // Decrypted, but not decompressed
    Damaged        // Cannot be opened, or is not a package
};

// Looks only at the tables of a package, so this is much faster than loading it.
PackageState checkPackage(const std::filesystem::path& path);

}
