#pragma once

#include "ClassFilter.hpp"
#include "Package.hpp"

#include <exception>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace dummygen {

// The packages that UDK does not have, so dummies of them are written completely. In the order in which
// UDK has to compile them
const std::vector<std::string>& dummyPackages();

// The game's packages that are needed: those above, and Core, Engine and GFxUI.
const std::vector<std::string>& gamePackages();

// The files of those in a folder, in the same order. A path is empty if the package is not there. Their
// names can end in _decrypted, and such files are preferred.
std::vector<std::filesystem::path> findGamePackages(const std::filesystem::path& folder);

// Whether a .uc file comes from this generator, or from the Python version. Its first line tells
bool isGenerated(std::string_view text);

struct GeneratorInput {
    std::vector<std::filesystem::path> game;       // Decrypted and decompressed packages
    std::vector<std::filesystem::path> udk;        // UDK's compiled scripts, to see what it lacks
    std::vector<std::filesystem::path> comments;   // Older dummies, compiled, to take comments and icons from
    ClassFilter filter;

    // Classes in UDK's scripts that an earlier run has added, such as engine.akevent. They have to be
    // written again, so they are treated as if UDK did not have them.
    std::unordered_set<std::string> generatedBefore;
};

struct GeneratedFile {
    std::string package;
    std::string name;    // Of the class
    std::string text;    // Latin-1, with the line ends of Windows
};

struct GeneratorResult {
    std::vector<GeneratedFile> files;
    int classCount = 0;          // Without those that only have enums and structs
    int removedCount = 0;        // By the filter
    std::vector<std::string> failures;    // What could not be read or written
    std::string report;
};

// Called with a percentage. Return false to cancel.
using GeneratorProgress = std::function<bool(int percent)>;

class Canceled : public std::exception {
public:
    const char* what() const noexcept override { return "canceled"; }
};

// Does not write anything to the disk. Throws a PackageError if a package cannot be read, or Canceled.
GeneratorResult generate(const GeneratorInput& input, const GeneratorProgress& progress = {});

}
