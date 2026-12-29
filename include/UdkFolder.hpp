#pragma once

#include <QDir>
#include <QString>
#include <QStringList>

#include <string>
#include <unordered_set>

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

private:
    QDir mDir;
};
