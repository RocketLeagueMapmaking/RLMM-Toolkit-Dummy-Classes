#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include "ClassFilter.hpp"

// Which of the game's classes are written.
enum class ClassSet {
    Base,        // Those of RL-Dummy-Classes
    Extended,    // Those that are useful for custom maps
    Full,        // All
    Custom       // A checklist of the user
};

struct ClassSetInfo {
    ClassSet set;
    QString name;           // Also in the settings
    QString icon;           // For toolkitIcon()
    QString description;
};

// In the order of their buttons
const QList<ClassSetInfo>& classSets();

// The checklist is a file, and only needed for Custom. Throws a dummygen::PackageError if it cannot be used.
dummygen::ClassFilter loadClassFilter(ClassSet set, const QString& checklist);

// A checklist to start with. It has all of the game's classes, with those marked that Extended leaves out.
QByteArray extendedChecklist();
