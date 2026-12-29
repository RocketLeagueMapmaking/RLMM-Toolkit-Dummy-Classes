#include "ClassFilter.hpp"

#include "Package.hpp"
#include "Text.hpp"

#include <algorithm>
#include <vector>

namespace dummygen {

namespace {

const std::string MARK_COLUMN = "Extraneous";
const std::string NAME_COLUMN = "Class";
const std::string REASON_COLUMN = "Possibly extraneous because";

using Row = std::vector<std::string>;

// Cells can be in quotes, with separators, line breaks and doubled quotes inside of them.
std::vector<Row> parseCsv(std::string_view text) {
    if (startsWith(text, "\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }
    // Excel writes semicolons in countries that have commas in numbers
    const std::string_view head = text.substr(0, text.find('\n'));
    const char separator = std::count(head.begin(), head.end(), ';') > std::count(head.begin(), head.end(), ',') ? ';' : ',';

    std::vector<Row> rows(1, Row(1));
    bool isQuoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        std::string& cell = rows.back().back();
        if (isQuoted) {
            if (c != '"') {
                cell += c;
            }
            else if (i + 1 < text.size() && text[i + 1] == '"') {
                cell += c;
                ++i;
            }
            else {
                isQuoted = false;
            }
        }
        else if (c == '"' && cell.empty()) {
            isQuoted = true;
        }
        else if (c == separator) {
            rows.back().emplace_back();
        }
        else if (c == '\n') {
            rows.emplace_back(1);
        }
        else if (c != '\r') {
            cell += c;
        }
    }
    return rows;
}

}

ClassFilter ClassFilter::onlyThese(std::string_view names) {
    ClassFilter filter;
    filter.mOnlyListed = true;
    for (const std::string& line : splitLines(names)) {
        const std::string name = trimmed(line);
        if (!name.empty()) {
            filter.mListed[lower(name)] = name;
        }
    }
    return filter;
}

ClassFilter ClassFilter::fromChecklist(std::string_view csv) {
    const std::vector<Row> rows = parseCsv(csv);
    const Row& head = rows.front();
    const auto column = [&head](const std::string& name) {
        return std::size_t(std::find(head.begin(), head.end(), name) - head.begin());
        };
    const std::size_t mark = column(MARK_COLUMN);
    const std::size_t name = column(NAME_COLUMN);
    const std::size_t reason = column(REASON_COLUMN);
    for (const auto& [position, title] : { std::pair(mark, MARK_COLUMN), std::pair(name, NAME_COLUMN) }) {
        if (position == head.size()) {
            throw PackageError("the list has no column " + title);
        }
    }

    ClassFilter filter;
    for (std::size_t i = 1; i < rows.size(); ++i) {
        const auto cell = [&row = rows[i]](std::size_t position) {
            return position < row.size() ? trimmed(row[position]) : std::string();
            };
        const std::string key = lower(cell(name));
        if (key.empty()) {
            continue;
        }
        filter.mListed[key] = cell(name);
        if (!cell(mark).empty()) {
            const std::string text = cell(reason);
            filter.mDropped[key] = text.empty() ? "No reason given" : text;
        }
    }
    return filter;
}

bool ClassFilter::drops(const std::string& name) const {
    return mOnlyListed ? !isListed(name) : mDropped.contains(lower(name));
}

bool ClassFilter::isListed(const std::string& name) const {
    return mListed.contains(lower(name));
}

std::string ClassFilter::reason(const std::string& name) const {
    const std::string* reason = mDropped.find(lower(name));
    return reason ? *reason : "Not in the list";
}

}
