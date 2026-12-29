#include "UdkFolder.hpp"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <algorithm>

#include "EngineIni.hpp"
#include "GeneratedClasses.hpp"
#include "Generator.hpp"

namespace {

const char* const SCRIPTS = "UDKGame/Script";
const char* const SOURCES = "Development/Src";
const char* const BACKUPS = "Development/DummyClassesBackup";
const char* const INI = "UDKGame/Config/DefaultEngine.ini";

// Those that the game has in common with UDK. Dummies are only added to these, not to UDK's other packages
const QStringList UDK_PACKAGES = { "Core", "Engine", "GFxUI" };

// How far the progress of installing is when UDK's sources were searched, and when the old classes are gone
const int SEARCHED_PERCENT = 40;
const int REMOVED_PERCENT = 50;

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

// From a path such as Engine/Classes/AkEvent.uc to a name such as engine.akevent
std::string className(const QString& path) {
    return (path.section('/', 0, 0) + "." + QFileInfo(path).completeBaseName()).toLower().toStdString();
}

QString shortDate(const QDateTime& date) {
    return date.toLocalTime().toString("yyyy-MM-dd");
}

// The clock is that of the record, which is written last. Whatever is newer was edited afterwards
bool isChanged(const QFileInfo& file, const ClassRecord::File& recorded, const QDateTime& recordTime) {
    return !file.exists() || file.size() != recorded.size || file.lastModified() > recordTime.addSecs(CLOCK_TOLERANCE_SECONDS);
}

bool writeFile(const QString& path, const QByteArray& content) {
    QSaveFile file(path);
    return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) && file.write(content) == content.size() && file.commit();
}

QString couldNot(const QString& what, const QString& path) {
    return QString("Could not %1 %2").arg(what, QDir::toNativeSeparators(path));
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
        return "Select the UDK installation folder";
    }
    for (const QString& path : { QString(SCRIPTS) + "/Engine.u", QString(SOURCES) }) {
        if (!mDir.exists(path)) {
            return "Invalid UDK folder. Not found: " + QDir::toNativeSeparators(path);
        }
    }
    return {};
}

// Not UDK.exe, because only UDK.com writes to its output what happens.
QString UdkFolder::compiler() const {
    for (const char* const path : { "Binaries/Win64/UDK.com", "Binaries/Win32/UDK.com" }) {
        if (mDir.exists(path)) {
            return mDir.absoluteFilePath(path);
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
    QString folder = SCRIPTS;
    for (const QFileInfo& backup : QDir(mDir.filePath(BACKUPS)).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
        if (QFile::exists(backup.filePath() + "/" + SCRIPTS + "/TAGame.u")) {
            folder = backup.filePath() + "/" + SCRIPTS;
            break;
        }
    }

    QStringList paths;
    // What comes later replaces the comments of the others
    for (const char* const name : { "TAGame.u", "ProjectX.u", "AkAudio.u" }) {
        const QString path = mDir.filePath(folder + "/" + name);
        if (QFile::exists(path)) {
            paths.append(path);
        }
    }
    return paths;
}

std::unordered_set<std::string> UdkFolder::generatedClasses(const Progress& progress) const {
    std::unordered_set<std::string> classes;
    for (const QString& name : ClassRecord::load(mDir.filePath(SOURCES)).addedToUdk) {
        classes.insert(name.toStdString());
    }
    // This opens every file of these packages, which takes a while if a virus scanner looks at them
    QFileInfoList files;
    for (const QString& package : UDK_PACKAGES) {
        files += QDir(mDir.filePath(QString(SOURCES) + "/" + package + "/Classes")).entryInfoList({ "*.uc" }, QDir::Files);
    }
    for (int i = 0; i < files.size(); ++i) {
        if (GeneratedClasses::isGenerated(files[i].filePath())) {
            classes.insert(className(QDir(mDir.filePath(SOURCES)).relativeFilePath(files[i].filePath())));
        }
        progress(100 * (i + 1) / int(files.size()));
    }
    return classes;
}

QMap<QString, int> UdkFolder::sourceCounts() const {
    QMap<QString, int> counts;
    const QDir sources(mDir.filePath(SOURCES));
    for (const QString& package : sources.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        counts.insert(package.toLower(), int(QDir(sources.filePath(package + "/Classes")).entryList({ "*.uc" }, QDir::Files).size()));
    }
    return counts;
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
        installed.description = "No Dummy Classes";
        return installed;
    }
    const QFileInfo latest = *std::max_element(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
        });
    const QFileInfo script(mDir.filePath(QString(SCRIPTS) + "/TAGame.u"));
    installed.isInIni = isInIni();
    installed.isCompiled = script.exists() && script.lastModified() >= latest.lastModified();

    const QDir sources(mDir.filePath(SOURCES));
    const ClassRecord record = ClassRecord::load(sources.path());
    if (record.isValid()) {
        const QDateTime time = QFileInfo(sources.filePath(ClassRecord::FILE_NAME)).lastModified();
        for (auto entry = record.files.begin(); entry != record.files.end(); ++entry) {
            installed.changedCount += isChanged(QFileInfo(sources.filePath(entry.key())), *entry, time) ? 1 : 0;
        }
        // Otherwise, something else has replaced them, such as UDK_RL_Setup
        if (installed.changedCount <= record.files.size() / 2) {
            installed.source = InstalledClasses::Source::Plugin;
            installed.record = record;
            installed.description = QString("%1, %L2 classes, generated %3 by plugin version %4")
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
        installed.description = QString("dummygen, %L1 classes, installed %2").arg(files.size()).arg(shortDate(latest.lastModified()));
        return installed;
    }

    installed.source = InstalledClasses::Source::HandMade;
    installed.description = QString("Unknown source, %L1 classes").arg(files.size());
    for (const Milestone& milestone : MILESTONES) {
        const QString path = sources.filePath(milestone.file);
        if (QFile::exists(path) && (!*milestone.text || contains(path, milestone.text))) {
            installed.description = QString("RL-Dummy-Classes (%1), %L2 classes").arg(milestone.month).arg(files.size());
            break;
        }
    }
    return installed;
}

// ---------- installing ----------

QString UdkFolder::install(const QString& folder, const Progress& progress) {
    ClassRecord record = ClassRecord::load(folder);
    if (!record.isValid()) {
        return "The output folder does not contain generated classes";
    }
    // Read everything first, so that nothing is replaced if the output folder is not complete
    QMap<QString, QByteArray> contents;
    for (auto entry = record.files.begin(); entry != record.files.end(); ++entry) {
        QFile file(QDir(folder).filePath(entry.key()));
        if (!file.open(QIODevice::ReadOnly)) {
            return "The output folder is incomplete. Generate the classes again. " + couldNot("read", file.fileName());
        }
        contents.insert(entry.key(), file.readAll());

        // UDK's own files are never replaced. This only happens if its scripts are older than their sources
        const QString path = mDir.filePath(QString(SOURCES) + "/" + entry.key());
        if (UDK_PACKAGES.contains(entry.key().section('/', 0, 0)) && QFile::exists(path) && !GeneratedClasses::isGenerated(path)) {
            return QString("%1 exists in UDK but is not compiled. Rebuild UDK, then generate the classes again")
                .arg(QDir::toNativeSeparators(entry.key()));
        }
    }

    mBackup.clear();
    std::unordered_set<std::string> added = generatedClasses([&progress](int percent) { progress(SEARCHED_PERCENT * percent / 100); });
    const QString error = removeInstalled(installedClasses(), added);
    if (!error.isEmpty()) {
        return error;
    }
    progress(REMOVED_PERCENT);

    const QDir sources(mDir.filePath(SOURCES));
    int written = 0;
    for (auto content = contents.begin(); content != contents.end(); ++content) {
        const QString path = sources.filePath(content.key());
        if (QFile::exists(path) && !backUp(path)) {
            return couldNot("copy", path);
        }
        if (!writeFile(path, *content)) {
            return couldNot("write", path);
        }
        if (UDK_PACKAGES.contains(content.key().section('/', 0, 0))) {
            added.insert(className(content.key()));
        }
        progress(REMOVED_PERCENT + (100 - REMOVED_PERCENT) * ++written / int(contents.size()));
    }

    record.addedToUdk.clear();
    for (const std::string& name : added) {
        record.addedToUdk.append(QString::fromStdString(name));
    }
    record.addedToUdk.sort();
    if (!record.save(sources.path())) {
        return couldNot("write", sources.filePath(ClassRecord::FILE_NAME));
    }
    return updateIni();
}

QString UdkFolder::removeInstalled(const InstalledClasses& installed, const std::unordered_set<std::string>& generated) {
    const QDir sources(mDir.filePath(SOURCES));
    if (installed.source == InstalledClasses::Source::Plugin) {
        // Other files in these folders are from the user, because the plugin has emptied them before
        const QDateTime time = QFileInfo(sources.filePath(ClassRecord::FILE_NAME)).lastModified();
        for (auto entry = installed.record.files.begin(); entry != installed.record.files.end(); ++entry) {
            const QString path = sources.filePath(entry.key());
            if (!QFile::exists(path)) {
                continue;
            }
            if (isChanged(QFileInfo(path), *entry, time) && !backUp(path)) {
                return couldNot("copy", path);
            }
            if (!QFile::remove(path)) {
                return couldNot("delete", path);
            }
        }
        return {};
    }

    // Before anything is moved, because these cannot be restored without rebuilding UDK
    if (installed.source == InstalledClasses::Source::HandMade) {
        for (const std::string& package : dummygen::dummyPackages()) {
            const QString path = mDir.filePath(QString(SCRIPTS) + "/" + QString::fromStdString(package) + ".u");
            if (QFile::exists(path) && !backUp(path)) {
                return couldNot("copy", path);
            }
        }
    }
    for (const std::string& package : dummygen::dummyPackages()) {
        const QString path = sources.filePath(QString::fromStdString(package));
        if (QFile::exists(path) && !backUp(path, true)) {
            return couldNot("move", path) + ". Verify that none of its files are open";
        }
    }
    for (const QString& package : UDK_PACKAGES) {
        for (const QFileInfo& file : QDir(sources.filePath(package + "/Classes")).entryInfoList({ "*.uc" }, QDir::Files)) {
            const bool isKnown = generated.count(className(sources.relativeFilePath(file.filePath()))) > 0;
            if (isKnown && GeneratedClasses::isGenerated(file.filePath()) && !backUp(file.filePath(), true)) {
                return couldNot("move", file.filePath());
            }
        }
    }
    return {};
}

// Copies or moves a file, or moves a folder. The backup has the same folders as UDK.
bool UdkFolder::backUp(const QString& path, bool move) {
    if (mBackup.isEmpty()) {
        const QString name = QDateTime::currentDateTime().toString("yyyy-MM-dd HH.mm.ss");
        mBackup = mDir.filePath(QString(BACKUPS) + "/" + name);
        for (int i = 2; QFile::exists(mBackup); ++i) {
            mBackup = mDir.filePath(QString("%1/%2 (%3)").arg(BACKUPS, name).arg(i));
        }
    }
    const QString copy = QDir(mBackup).filePath(mDir.relativeFilePath(path));
    if (!QDir().mkpath(QFileInfo(copy).path())) {
        return false;
    }
    return move ? QDir().rename(path, copy) : QFile::copy(path, copy);
}

// ---------- DefaultEngine.ini ----------

bool UdkFolder::isInIni() const {
    QFile file(mDir.filePath(INI));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray ini = file.readAll();
    return EngineIni::withDummyPackages(ini) == ini;
}

QString UdkFolder::updateIni() {
    QFile file(mDir.filePath(INI));
    if (!file.open(QIODevice::ReadOnly)) {
        return couldNot("read", file.fileName());
    }
    const QByteArray before = file.readAll();
    file.close();
    const QByteArray after = EngineIni::withDummyPackages(before);
    if (after == before) {
        return {};
    }
    if (!backUp(file.fileName())) {
        return couldNot("copy", file.fileName());
    }
    return writeFile(file.fileName(), after) ? QString() : couldNot("write", file.fileName()) + ". Verify that the file is not read-only";
}
