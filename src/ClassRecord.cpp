#include "ClassRecord.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

ClassRecord ClassRecord::load(const QString& folder) {
    QFile file(QDir(folder).filePath(FILE_NAME));
    if (folder.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    ClassRecord record;
    record.set = json.value("set").toString();
    record.version = json.value("version").toString();
    record.date = QDateTime::fromString(json.value("date").toString(), Qt::ISODate);
    record.classCount = json.value("classCount").toInt();
    record.addedToUdk = json.value("addedToUdk").toVariant().toStringList();
    const QJsonObject files = json.value("files").toObject();
    for (auto entry = files.begin(); entry != files.end(); ++entry) {
        const QJsonArray values = entry.value().toArray();
        record.files.insert(entry.key(), { qint64(values.at(0).toDouble()), values.at(1).toString() });
    }
    return record;
}

bool ClassRecord::save(const QString& folder) const {
    QJsonObject entries;
    for (auto entry = files.begin(); entry != files.end(); ++entry) {
        entries.insert(entry.key(), QJsonArray{ entry->size, entry->hash });
    }
    const QJsonObject json = {
        { "set", set },
        { "version", version },
        { "date", date.toUTC().toString(Qt::ISODate) },
        { "classCount", classCount },
        { "addedToUdk", QJsonArray::fromStringList(addedToUdk) },
        { "files", entries },
    };
    QSaveFile file(QDir(folder).filePath(FILE_NAME));
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(json).toJson()) > 0 && file.commit();
}

ClassRecord::Difference ClassRecord::differenceTo(const ClassRecord& other) const {
    Difference difference;
    for (auto entry = files.begin(); entry != files.end(); ++entry) {
        const auto old = other.files.find(entry.key());
        if (old == other.files.end()) {
            ++difference.added;
        }
        else if (!(*old == *entry)) {
            ++difference.changed;
        }
    }
    for (auto entry = other.files.begin(); entry != other.files.end(); ++entry) {
        difference.removed += files.contains(entry.key()) ? 0 : 1;
    }
    return difference;
}
