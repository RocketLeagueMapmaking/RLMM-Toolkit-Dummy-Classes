#include "ClassSets.hpp"

#include <QFile>

#include "Package.hpp"

namespace {

// Throws a dummygen::PackageError.
QByteArray readFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw dummygen::PackageError("The file could not be opened");
    }
    return file.readAll();
}

}

const QList<ClassSetInfo>& classSets() {
    static const QList<ClassSetInfo> instance = {
        { ClassSet::Base, "Base", "navigation/layers-1",
            "The classes of RL-Dummy-Classes" },
        { ClassSet::Recommended, "Recommended", "navigation/layers-2",
            "Updated and improved classes" },
        { ClassSet::Full, "Full", "navigation/layers-4",
            "All of the game's classes" },
        { ClassSet::Custom, "Custom", "misc/items-list",
            "Your own checklist, a .csv file. x in Extraneous removes them." },
    };
    return instance;
}

dummygen::ClassFilter loadClassFilter(ClassSet set, const QString& checklist) {
    switch (set) {
    case ClassSet::Base:
        return dummygen::ClassFilter::onlyThese(readFile(":/DummyClasses/lists/base.txt").toStdString());
    case ClassSet::Recommended:
        return dummygen::ClassFilter::fromChecklist(recommendedChecklist().toStdString());
    case ClassSet::Full:
        return {};
    case ClassSet::Custom:
        return dummygen::ClassFilter::fromChecklist(readFile(checklist).toStdString());
    }
    return {};
}

QByteArray recommendedChecklist() {
    return readFile(":/DummyClasses/lists/recommended.csv");
}
