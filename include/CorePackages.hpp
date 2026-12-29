#pragma once

#include <QList>
#include <QString>

#include <filesystem>
#include <vector>

// The game's six packages that have the classes, in a folder that the user chooses. They are only usable
// after something else has decrypted and decompressed them.
class CorePackages {
public:
    enum class State { Missing, Encrypted, Compressed, Damaged, Ready };

    struct Package {
        QString name;
        std::filesystem::path path;    // Empty if it is missing
        State state = State::Missing;
    };

    // Looks at all of them again. It only reads their tables, so this is fast enough for the UI thread
    void scan(const QString& folder);

    const QList<Package>& packages() const { return mPackages; }
    std::vector<std::filesystem::path> paths() const;

    bool isReady() const;
    QString summary() const;    // What to do about those that are not ready

private:
    bool has(State state) const;

    QString mFolder;
    QList<Package> mPackages;
};
