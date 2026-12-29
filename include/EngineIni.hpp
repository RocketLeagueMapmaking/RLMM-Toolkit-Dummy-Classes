#pragma once

#include <QByteArray>

// UDK's DefaultEngine.ini lists the packages that it compiles.
namespace EngineIni {

// Adds AKAudio, ProjectX and TAGame to EditPackages, if they are not there once and in this order. Keeps
// everything else as it is, and returns the same bytes if there is nothing to do.
QByteArray withDummyPackages(const QByteArray& ini);

}
