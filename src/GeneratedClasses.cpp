#include "GeneratedClasses.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>

namespace {

QString relativePath(const dummygen::GeneratedFile& file) {
    return QString::fromStdString(file.package + "/Classes/" + file.name + ".uc");
}

bool writeFile(const QString& path, const std::string& content) {
    QSaveFile file(path);
    return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly)
        && file.write(content.data(), qint64(content.size())) == qint64(content.size()) && file.commit();
}

}

bool GeneratedClasses::isGenerated(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && dummygen::isGenerated(file.readLine(1000).toStdString());
}

QString GeneratedClasses::save(const dummygen::GeneratorResult& result, const QString& folder) {
    const QDir dir(folder);
    QSet<QString> names;    // In lower case, like Windows compares them
    for (const dummygen::GeneratedFile& file : result.files) {
        const QString path = relativePath(file);
        if (dir.exists(path) && !isGenerated(dir.filePath(path))) {
            return "The output folder has other classes in it, such as " + QDir::toNativeSeparators(path);
        }
        names.insert(path.toLower());
    }

    for (const std::string& package : dummygen::gamePackages()) {
        const QDir classes(dir.filePath(QString::fromStdString(package) + "/Classes"));
        for (const QFileInfo& file : classes.entryInfoList({ "*.uc" }, QDir::Files)) {
            const QString path = file.filePath();
            if (!names.contains(dir.relativeFilePath(path).toLower()) && isGenerated(path) && !QFile::remove(path)) {
                return "Could not delete " + QDir::toNativeSeparators(path);
            }
        }
    }

    for (const dummygen::GeneratedFile& file : result.files) {
        const QString path = dir.filePath(relativePath(file));
        if (!writeFile(path, file.text)) {
            return "Could not write " + QDir::toNativeSeparators(path);
        }
    }
    if (!writeFile(dir.filePath(REPORT_FILE), result.report)) {
        return "Could not write the report";
    }
    return {};
}
