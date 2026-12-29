#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <string>
#include <unordered_set>

#include "ClassRecord.hpp"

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
};

// A UDK installation: the folder that has Binaries, Development and UDKGame in it.
class UdkFolder {
public:
    explicit UdkFolder(const QString& path);

    // Why it cannot be used, or an empty string
    QString problem() const;

    // The compiled scripts, without those of dummy classes
    QStringList scripts() const;

    // The compiled scripts of dummy classes, which can have comments and icons
    QStringList dummyScripts() const;

    // Generated classes in packages that UDK has itself, such as engine.akevent
    std::unordered_set<std::string> generatedClasses() const;

    // Looks at Development\Src
    InstalledClasses installedClasses() const;

private:
    QFileInfoList dummySources() const;

    QDir mDir;
};
