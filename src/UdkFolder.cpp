#include "UdkFolder.hpp"

#include <QFileInfo>

#include "GeneratedClasses.hpp"
#include "Generator.hpp"

namespace {

const char* const SCRIPTS = "UDKGame/Script";
const char* const SOURCES = "Development/Src";

// Those that the game has in common with UDK. Dummies are only added to these, not to UDK's other packages
const QStringList UDK_PACKAGES = { "Core", "Engine", "GFxUI" };

bool isDummyPackage(const QString& name) {
    for (const std::string& package : dummygen::dummyPackages()) {
        if (name.compare(QString::fromStdString(package), Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

}

UdkFolder::UdkFolder(const QString& path) :
    mDir(path)
{
}

QString UdkFolder::problem() const {
    if (mDir.path().isEmpty() || mDir.path() == "." || !mDir.exists()) {
        return "Choose the folder of your UDK";
    }
    for (const QString& path : { QString(SCRIPTS) + "/Engine.u", QString(SOURCES) }) {
        if (!mDir.exists(path)) {
            return "This is not a UDK, it has no " + QDir::toNativeSeparators(path);
        }
    }
    return {};
}

QStringList UdkFolder::scripts() const {
    QStringList paths;
    for (const QFileInfo& file : QDir(mDir.filePath(SCRIPTS)).entryInfoList({ "*.u" }, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
        if (!isDummyPackage(file.completeBaseName())) {
            paths.append(file.filePath());
        }
    }
    return paths;
}

QStringList UdkFolder::dummyScripts() const {
    QStringList paths;
    // Most comments are in TAGame. What comes later replaces them
    for (const char* const name : { "TAGame.u", "ProjectX.u", "AkAudio.u" }) {
        for (const QFileInfo& file : QDir(mDir.filePath(SCRIPTS)).entryInfoList({ name }, QDir::Files)) {
            paths.append(file.filePath());
        }
    }
    return paths;
}

std::unordered_set<std::string> UdkFolder::generatedClasses() const {
    std::unordered_set<std::string> classes;
    for (const QString& package : UDK_PACKAGES) {
        const QDir folder(mDir.filePath(QString(SOURCES) + "/" + package + "/Classes"));
        for (const QFileInfo& file : folder.entryInfoList({ "*.uc" }, QDir::Files)) {
            if (GeneratedClasses::isGenerated(file.filePath())) {
                classes.insert((package + "." + file.completeBaseName()).toLower().toStdString());
            }
        }
    }
    return classes;
}
