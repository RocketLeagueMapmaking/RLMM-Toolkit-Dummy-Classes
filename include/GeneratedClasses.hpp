#pragma once

#include <QString>

#include "Generator.hpp"
#include "Progress.hpp"

// The folder that the generated classes are saved in. Like UDK's Development\Src, it has a folder for each
// package with a folder Classes in it.
namespace GeneratedClasses {

constexpr char REPORT_FILE[] = "report.txt";

// Whether a .uc file was generated, by this plugin or by the Python version
bool isGenerated(const QString& file);

// Also deletes what an earlier run has left there. Returns what went wrong, or an empty string. Does not
// touch files that were not generated: if one is in the way, nothing is saved.
QString save(const dummygen::GeneratorResult& result, const QString& set, const QString& folder, const Progress& progress);

}
