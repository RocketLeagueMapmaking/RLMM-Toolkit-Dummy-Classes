#include "ClassSets.hpp"

#include <QFile>

#include "Package.hpp"

namespace {

// Throws a dummygen::PackageError.
QByteArray readFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw dummygen::PackageError("the list could not be opened");
    }
    return file.readAll();
}

}

const QList<ClassSetInfo>& classSets() {
    static const QList<ClassSetInfo> instance = {
        { ClassSet::Base, "Base", "navigation/layers-1",
            "The classes of RL-Dummy-Classes, as far as the game still has them" },
        { ClassSet::Extended, "Extended", "navigation/layers-2",
            "All classes that are useful for custom maps, and those that are new in the game" },
        { ClassSet::Full, "Full", "navigation/layers-4",
            "All of the game's classes" },
        { ClassSet::Custom, "Custom", "misc/items-list",
            "Your own checklist, a .csv file. Any mark in the column Extraneous leaves out the class in the column Class" },
    };
    return instance;
}

dummygen::ClassFilter loadClassFilter(ClassSet set, const QString& checklist) {
    switch (set) {
    case ClassSet::Base:
        return dummygen::ClassFilter::onlyThese(readFile(":/DummyClasses/lists/base.txt").toStdString());
    case ClassSet::Extended:
        return dummygen::ClassFilter::fromChecklist(extendedChecklist().toStdString());
    case ClassSet::Full:
        return {};
    case ClassSet::Custom:
        return dummygen::ClassFilter::fromChecklist(readFile(checklist).toStdString());
    }
    return {};
}

QByteArray extendedChecklist() {
    return readFile(":/DummyClasses/lists/extended.csv");
}
