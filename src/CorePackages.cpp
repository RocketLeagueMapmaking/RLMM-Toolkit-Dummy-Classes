#include "CorePackages.hpp"

#include <QFileInfo>

#include <algorithm>

#include "Generator.hpp"
#include "PackageCheck.hpp"

namespace {

CorePackages::State toState(dummygen::PackageState state) {
    switch (state) {
    case dummygen::PackageState::Ready:
        return CorePackages::State::Ready;
    case dummygen::PackageState::Encrypted:
        return CorePackages::State::Encrypted;
    case dummygen::PackageState::Compressed:
        return CorePackages::State::Compressed;
    case dummygen::PackageState::Damaged:
        break;
    }
    return CorePackages::State::Damaged;
}

}

void CorePackages::scan(const QString& folder) {
    mFolder = folder;
    std::vector<std::filesystem::path> paths(dummygen::gamePackages().size());
    if (!folder.isEmpty()) {    // That would be the current folder
        paths = dummygen::findGamePackages(QFileInfo(folder).filesystemFilePath());
    }

    mPackages.clear();
    for (std::size_t i = 0; i < paths.size(); ++i) {
        const State state = paths[i].empty() ? State::Missing : toState(dummygen::checkPackage(paths[i]));
        mPackages.append({ QString::fromStdString(dummygen::gamePackages()[i]), paths[i], state });
    }
}

std::vector<std::filesystem::path> CorePackages::paths() const {
    std::vector<std::filesystem::path> paths;
    for (const Package& package : mPackages) {
        paths.push_back(package.path);
    }
    return paths;
}

bool CorePackages::isReady() const {
    return !mPackages.isEmpty() && std::all_of(mPackages.begin(), mPackages.end(), [](const Package& package) {
        return package.state == State::Ready;
        });
}

bool CorePackages::has(State state) const {
    return std::any_of(mPackages.begin(), mPackages.end(), [state](const Package& package) { return package.state == state; });
}

QString CorePackages::summary() const {
    if (mFolder.isEmpty()) {
        return "Select the folder containing the decrypted and decompressed Core UPKs";
    }
    if (isReady()) {
        return "All Core UPKs are decrypted and decompressed";
    }
    if (has(State::Encrypted) || has(State::Compressed)) {
        return "The Core UPKs must be decrypted and decompressed";
    }
    if (has(State::Damaged)) {
        return "One or more files are not valid packages";
    }
    return "One or more Core UPKs are missing from this folder";
}
