#pragma once

#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QString>
#include <QStringList>

#include <string>
#include <unordered_set>

#include "ClassRecord.hpp"
#include "Progress.hpp"

// The dummy classes that a UDK has.
struct InstalledClasses {
    enum class Source {
        None,
        HandMade,     // RL-Dummy-Classes, or something that is not known
        Python,       // dummygen
        Plugin
    };

    Source source = Source::None;
    QString description;       // Where they come from, and their version
    ClassRecord record;        // Only from the plugin
    int changedCount = 0;      // Files that were edited or deleted after the plugin has installed them
    bool isCompiled = true;    // Whether UDK was rebuilt since then
    bool isInIni = true;       // Whether DefaultEngine.ini has the packages

    // Whether installing others needs a backup of these
    bool isWorthKeeping() const { return changedCount > 0 || source == Source::HandMade || source == Source::Python; }
};

// A UDK installation: the folder that has Binaries, Development and UDKGame in it.
class UdkFolder {
public:
    explicit UdkFolder(const QString& path);

    // Why it cannot be used, or an empty string
    QString problem() const;

    // The program that compiles scripts, or an empty string
    QString compiler() const;

    // The compiled scripts, without those of dummy classes
    QStringList scripts() const;

    // The compiled scripts of dummy classes, to take comments and icons from. Hand-made ones have the most,
    // so those are taken from the backup if they were replaced
    QStringList dummyScripts() const;

    // Generated classes in packages that UDK has itself, such as engine.akevent. Also earlier ones, because
    // the compiled scripts can still have them
    std::unordered_set<std::string> generatedClasses(const Progress& progress) const;

    // The number of source files of each package, by its name in lower case
    QMap<QString, int> sourceCounts() const;

    // Looks at Development\Src
    InstalledClasses installedClasses() const;

    // Replaces the dummy classes with those in the output folder, and adds their packages to
    // DefaultEngine.ini. Returns what went wrong, or an empty string.
    //
    // Hand-made and edited classes are kept in a new folder in Development\DummyClassesBackup, which
    // backupPath() returns afterwards. It is empty if there was nothing to keep.
    QString install(const QString& folder, const Progress& progress);
    QString backupPath() const { return mBackup; }

    // Adds the packages of the dummy classes to DefaultEngine.ini if they are missing. Backs it up before. Returns what
    // went wrong, or an empty string.
    QString updateIni();

private:
    QFileInfoList dummySources() const;
    bool isInIni() const;

    QString removeInstalled(const InstalledClasses& installed, const std::unordered_set<std::string>& generated);
    bool backUp(const QString& path, bool move = false);

    QDir mDir;
    QString mBackup;
};
