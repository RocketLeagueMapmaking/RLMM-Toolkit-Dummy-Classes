#include "EngineIni.hpp"

#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace {

// In the order in which UDK has to compile them
const QStringList PACKAGES = { "AKAudio", "ProjectX", "TAGame" };
const char* const SECTION = "[UnrealEd.EditorEngine]";
const QByteArray UTF16_MARK = "\xFF\xFE";

bool isSection(const QString& line) {
    return line.trimmed().startsWith('[');
}

QStringList update(QStringList lines) {
    static const QRegularExpression pattern("^\\s*[+.]?EditPackages\\s*=\\s*\"?(\\w+)", QRegularExpression::CaseInsensitiveOption);

    int section = -1;
    int insertAt = -1;     // Behind the last package, or where the first of ours was
    QList<int> ours;
    QStringList found;
    for (int i = 0; i < lines.size(); ++i) {
        if (isSection(lines[i])) {
            const bool isWanted = lines[i].trimmed().compare(SECTION, Qt::CaseInsensitive) == 0;
            if (section >= 0 && !isWanted) {
                break;
            }
            if (isWanted && section < 0) {
                section = i;
                insertAt = i + 1;
            }
            continue;
        }
        const QRegularExpressionMatch match = pattern.match(lines[i]);
        if (section < 0 || !match.hasMatch()) {
            continue;
        }
        if (PACKAGES.contains(match.captured(1), Qt::CaseInsensitive)) {
            ours.append(i);
            found.append(match.captured(1));
        }
        else if (ours.isEmpty()) {
            insertAt = i + 1;
        }
    }
    if (found.join(',').compare(PACKAGES.join(','), Qt::CaseInsensitive) == 0) {
        return lines;
    }

    if (section < 0) {
        while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) {
            lines.removeLast();
        }
        lines.append({ "", SECTION, "" });
        insertAt = int(lines.size()) - 1;
    }
    if (!ours.isEmpty()) {
        insertAt = ours.first();
        for (int i = int(ours.size()) - 1; i >= 0; --i) {
            lines.removeAt(ours[i]);
        }
    }
    for (int i = 0; i < PACKAGES.size(); ++i) {
        lines.insert(insertAt + i, "+EditPackages=" + PACKAGES[i]);
    }
    return lines;
}

}

QByteArray EngineIni::withDummyPackages(const QByteArray& ini) {
    // Usually one byte per character, but UDK also reads UTF-16
    const bool isWide = ini.startsWith(UTF16_MARK);
    const QString text = isWide ? QString::fromUtf16(reinterpret_cast<const char16_t*>(ini.constData()), ini.size() / 2) : QString::fromLatin1(ini);
    const QString lineEnd = text.contains("\r\n") || !text.contains('\n') ? "\r\n" : "\n";

    const QStringList before = text.split(lineEnd);
    const QStringList after = update(before);
    if (after == before) {
        return ini;
    }
    const QString result = after.join(lineEnd);
    // Qt has removed the mark
    return isWide ? UTF16_MARK + QByteArray(reinterpret_cast<const char*>(result.utf16()), result.size() * 2) : result.toLatin1();
}
