#include "UdkFolder.hpp"

#include <QFile>
#include <QFileInfo>

#include <algorithm>

#include "GeneratedClasses.hpp"
#include "Generator.hpp"

namespace {

const char* const SCRIPTS = "UDKGame/Script";
const char* const SOURCES = "Development/Src";

// Those that the game has in common with UDK. Dummies are only added to these, not to UDK's other packages
const QStringList UDK_PACKAGES = { "Core", "Engine", "GFxUI" };

const int SAMPLE_SIZE = 10;                // Files that are looked at to tell where all of them come from
const int CLOCK_TOLERANCE_SECONDS = 2;    // Some file systems only store every other second

// Classes that were new in a version of RL-Dummy-Classes, latest first. The repository has no version
// numbers, so these are the months.
struct Milestone {
    const char* month;
    const char* file;
    const char* text;    // What the file has to contain, if it is an older one that was changed
};

const Milestone MILESTONES[] = {
    { "October 2025", "TAGame/Classes/GoalCrossbarVolume_TA.uc", "" },
    { "June 2023", "TAGame/Classes/BreakOutActor_Platform_TA.uc", "FULL_SIZE_NEIGHBORS" },
    { "May 2022", "TAGame/Classes/CarDemoActor_TA.uc", "" },
    { "January 2022", "ProjectX/Classes/AnimateParametersComponent_X.uc", "" },
    { "December 2021", "TAGame/Classes/BreakoutFloor_TA.uc", "" },
    { "June 2021", "TAGame/Classes/DataAsset_ESportsTeam_TA.uc", "" },
    { "February 2021", "AkAudio/Classes/AkDevice.uc", "" },
    { "January 2021", "TAGame/Classes/DynamicMeshActor_TA.uc", "" },
    { "March 2020", "ProjectX/Classes/Explosion_X.uc", "" },
    { "February 2020", "TAGame/Classes/Goal_TA.uc", "" },
};

bool contains(const QString& path, const char* text) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && file.readAll().contains(text);
}

QString shortDate(const QDateTime& date) {
    return date.toLocalTime().toString("yyyy-MM-dd");
}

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
    // What comes later replaces the comments of the others
    for (const char* const name : { "TAGame.u", "ProjectX.u", "AkAudio.u" }) {
        const QString path = mDir.filePath(QString(SCRIPTS) + "/" + name);
        if (QFile::exists(path)) {
            paths.append(path);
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

// Those of the packages that UDK does not have itself
QFileInfoList UdkFolder::dummySources() const {
    QFileInfoList files;
    for (const std::string& package : dummygen::dummyPackages()) {
        const QDir folder(mDir.filePath(QString(SOURCES) + "/" + QString::fromStdString(package) + "/Classes"));
        files += folder.entryInfoList({ "*.uc" }, QDir::Files);
    }
    return files;
}

InstalledClasses UdkFolder::installedClasses() const {
    InstalledClasses installed;
    const QFileInfoList files = dummySources();
    if (files.isEmpty()) {
        installed.description = "No dummy classes";
        return installed;
    }
    const QFileInfo latest = *std::max_element(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
        });
    const QFileInfo script(mDir.filePath(QString(SCRIPTS) + "/TAGame.u"));
    installed.isCompiled = script.exists() && script.lastModified() >= latest.lastModified();

    // The record is written last, so whatever is newer was edited afterwards
    const QDir sources(mDir.filePath(SOURCES));
    const ClassRecord record = ClassRecord::load(sources.path());
    if (record.isValid()) {
        const QDateTime end = QFileInfo(sources.filePath(ClassRecord::FILE_NAME)).lastModified().addSecs(CLOCK_TOLERANCE_SECONDS);
        for (auto entry = record.files.begin(); entry != record.files.end(); ++entry) {
            const QFileInfo file(sources.filePath(entry.key()));
            installed.changedCount += !file.exists() || file.size() != entry->size || file.lastModified() > end ? 1 : 0;
        }
        // Otherwise, something else has replaced them, such as UDK_RL_Setup
        if (installed.changedCount <= record.files.size() / 2) {
            installed.source = InstalledClasses::Source::Plugin;
            installed.record = record;
            installed.description = QString("%1, %L2 classes, made on %3 with version %4 of this plugin")
                .arg(record.set).arg(record.classCount).arg(shortDate(record.date), record.version);
            return installed;
        }
        installed.changedCount = 0;
    }

    int generatedCount = 0;
    const int sampleCount = qMin(SAMPLE_SIZE, int(files.size()));
    for (int i = 0; i < sampleCount; ++i) {
        generatedCount += GeneratedClasses::isGenerated(files[i * files.size() / sampleCount].filePath()) ? 1 : 0;
    }
    if (generatedCount > sampleCount / 2) {
        installed.source = InstalledClasses::Source::Python;
        installed.description = QString("%L1 classes of dummygen, copied on %2").arg(files.size()).arg(shortDate(latest.lastModified()));
        return installed;
    }

    installed.source = InstalledClasses::Source::HandMade;
    installed.description = QString("%L1 unknown classes").arg(files.size());
    for (const Milestone& milestone : MILESTONES) {
        const QString path = sources.filePath(milestone.file);
        if (QFile::exists(path) && (!*milestone.text || contains(path, milestone.text))) {
            installed.description = QString("RL-Dummy-Classes of %1, %L2 classes").arg(milestone.month).arg(files.size());
            break;
        }
    }
    return installed;
}
