#pragma once

#include <QDateTime>
#include <QMap>
#include <QString>
#include <QStringList>

// What the plugin has generated. It is saved as DummyClasses.json next to the packages' folders, and comes
// along when the classes are installed. This is how the plugin knows what UDK has.
struct ClassRecord {
    struct File {
        qint64 size = 0;
        QString hash;    // SHA-1

        bool operator==(const File& other) const { return size == other.size && hash == other.hash; }
    };

    struct Difference {
        int added = 0;
        int changed = 0;
        int removed = 0;

        bool isEmpty() const { return added == 0 && changed == 0 && removed == 0; }
    };

    static constexpr char FILE_NAME[] = "DummyClasses.json";

    // Without files if there is none, or if it is damaged
    static ClassRecord load(const QString& folder);
    bool save(const QString& folder) const;

    bool isValid() const { return !files.isEmpty(); }

    // What changes when the other one is replaced with this one
    Difference differenceTo(const ClassRecord& other) const;

    QString set;          // Such as Recommended
    QString version;      // Of the plugin
    QDateTime date;
    int classCount = 0;
    QMap<QString, File> files;    // By path, such as TAGame/Classes/Goal_TA.uc

    // Only of installed classes: all that were ever added to packages that UDK has itself, such as
    // engine.akevent. UDK's compiled scripts can still have them after they were deleted.
    QStringList addedToUdk;
};
