#include "Generator.hpp"

#include "Target.hpp"
#include "Text.hpp"
#include "World.hpp"
#include "Writer.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <system_error>
#include <unordered_map>

namespace dummygen {

namespace {

using Paths = std::vector<std::filesystem::path>;

// How far reading has come: up to this many percent. The rest is for writing
const int READING_PERCENT = 40;

class ProgressCounter {
public:
    ProgressCounter(const GeneratorProgress& progress, const GeneratorInput& input) :
        mProgress(progress)
    {
        for (const Paths* paths : { &input.game, &input.udk, &input.comments }) {
            for (const std::filesystem::path& path : *paths) {
                mTotalSize += sizeOf(path);
            }
        }
    }

    void packageRead(const std::filesystem::path& path) {
        mReadSize += sizeOf(path);
        report(int(READING_PERCENT * mReadSize / mTotalSize));
    }

    void classWritten(std::size_t count, std::size_t total) { report(READING_PERCENT + int((100 - READING_PERCENT) * count / total)); }

private:
    void report(int percent) {
        if (mProgress && !mProgress(percent)) {
            throw Canceled();
        }
    }

    static std::uint64_t sizeOf(const std::filesystem::path& path) {
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(path, error);
        return error ? 0 : size;
    }

    const GeneratorProgress& mProgress;
    std::uint64_t mTotalSize = 1;    // Not 0, because it is divided by
    std::uint64_t mReadSize = 0;
};

std::unique_ptr<World> loadWorld(const Paths& paths, ProgressCounter& progress) {
    std::vector<std::unique_ptr<Package>> packages;
    for (const std::filesystem::path& path : paths) {
        packages.push_back(Package::load(path));
        progress.packageRead(path);
    }
    return std::make_unique<World>(std::move(packages));
}

std::string counted(const std::string& what, std::size_t count) {
    return what + " (" + std::to_string(count) + "):";
}

// Which classes the filter has removed, by reason, and what that has done to the others.
void reportFilter(std::vector<std::string>& lines, const ClassFilter& filter, Target& target, const Writer& writer) {
    lines.push_back("Removed classes: " + std::to_string(target.filtered().size()));
    if (filter.keepsUnlisted()) {
        OrderedMap<std::vector<std::string>> reasons;
        for (const auto& [key, c] : target.filtered()) {
            reasons[filter.reason(c->name())].push_back(c->name());
        }
        std::vector<OrderedMap<std::vector<std::string>>::Entry> sorted(reasons.begin(), reasons.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
            return a.second.size() != b.second.size() ? a.second.size() > b.second.size() : a.first < b.first;
            });
        for (const auto& [reason, names] : sorted) {
            lines.push_back("  " + counted(reason, names.size()));
            lines.push_back(wrappedNames(names));
        }
    }
    if (!target.keptParents().empty()) {
        lines.push_back(counted("Classes kept as parents of other classes, although marked for removal", target.keptParents().size()));
        lines.push_back(wrappedNames(target.keptParents()));
    }

    std::vector<OrderedMap<Writer::LostSettings>::Entry> lost(writer.lostSettings().begin(), writer.lostSettings().end());
    std::sort(lost.begin(), lost.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::size_t count = 0;
    for (const auto& entry : lost) {
        count += entry.second.size();
    }
    if (count > 0) {
        lines.push_back(counted("Properties removed because their type was removed", count));
        for (const auto& [owner, settings] : lost) {
            std::vector<std::string> shown;
            for (const auto& [name, type] : settings) {
                shown.push_back(name + " (" + type + ")");
            }
            lines.push_back(wrapped(owner + ": " + join(shown, ", "), "  ", "      "));
        }
    }

    std::vector<std::string> added;
    for (const auto& [key, c] : target.written()) {
        if (!filter.isListed(c->name())) {
            added.push_back(c->name());
        }
    }
    if (!added.empty() && filter.keepsUnlisted()) {
        lines.push_back(counted("Included classes that are not listed, possibly new in the game", added.size()));
        lines.push_back(wrappedNames(added));
    }
    std::unordered_set<std::string> known;
    for (const std::unique_ptr<Package>& package : target.game().packages()) {
        for (const Object& object : package->exports()) {
            if (object.className == "Class") {
                known.insert(lower(object.name));
            }
        }
    }
    std::vector<std::string> gone;
    for (const auto& [key, name] : filter.listed()) {
        if (known.count(key) == 0) {
            gone.push_back(name);
        }
    }
    if (!gone.empty()) {
        lines.push_back(counted("Listed classes not found in the packages", gone.size()));
        lines.push_back(wrappedNames(gone));
    }
}

void reportList(std::vector<std::string>& lines, const std::string& title, const std::vector<std::string>& list) {
    if (!list.empty()) {
        lines.push_back(counted(title, list.size()));
        for (const std::string& item : list) {
            lines.push_back("  " + item);
        }
    }
}

std::string withThousands(int number) {
    std::string text = std::to_string(number);
    for (int i = int(text.size()) - 3; i > 0; i -= 3) {
        text.insert(std::size_t(i), ",");
    }
    return text;
}

void reportLeftOut(std::vector<std::string>& lines, const OrderedMap<int>& leftOut) {
    static const std::string missing = " is missing";
    OrderedMap<int> summary;
    std::vector<std::pair<std::string, int>> types;
    for (const auto& [reason, count] : leftOut) {
        if (endsWith(reason, missing)) {
            types.emplace_back(reason.substr(0, reason.size() - missing.size()), count);
            summary["missing in UDK"] += count;
        }
        else if (endsWith(reason, " is filtered out")) {
            summary["depends on a removed class"] += count;
        }
        else if (startsWith(reason, "overrides")) {
            summary["overrides an existing function"] += count;
        }
        else {
            summary[reason] += count;
        }
    }
    if (summary.empty()) {
        return;
    }
    const auto isMore = [](const auto& a, const auto& b) { return a.second > b.second; };
    std::vector<std::pair<std::string, int>> sorted(summary.begin(), summary.end());
    std::stable_sort(sorted.begin(), sorted.end(), isMore);
    lines.push_back("Declarations commented out, by reason:");
    for (const auto& [reason, count] : sorted) {
        const std::string number = withThousands(count);
        lines.push_back("  " + std::string(number.size() < 6 ? 6 - number.size() : 0, ' ') + number + "  " + reason);
    }
    std::stable_sort(types.begin(), types.end(), isMore);
    std::vector<std::string> shown;
    for (std::size_t i = 0; i < types.size() && i < 15; ++i) {
        shown.push_back(types[i].first + " (" + std::to_string(types[i].second) + ")");
    }
    if (!shown.empty()) {
        lines.push_back("Most frequently missing: " + join(shown, ", "));
    }
}

}

const std::vector<std::string>& dummyPackages() {
    static const std::vector<std::string> packages = { "AkAudio", "ProjectX", "TAGame" };
    return packages;
}

const std::vector<std::string>& gamePackages() {
    static const std::vector<std::string> packages = { "AkAudio", "Core", "Engine", "GFxUI", "ProjectX", "TAGame" };
    return packages;
}

std::vector<std::filesystem::path> findGamePackages(const std::filesystem::path& folder) {
    Paths found(gamePackages().size());
    std::error_code error;    // Without it, a folder that is not there would throw
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        const std::filesystem::path& path = entry.path();
        const std::string extension = lower(toText(path.extension()));
        if (extension != ".upk" && extension != ".u") {
            continue;
        }
        const std::string title = Package::titleOf(path);
        for (std::size_t i = 0; i < found.size(); ++i) {
            const bool isDecrypted = path.stem().native().size() > title.size();
            if (sameText(title, gamePackages()[i]) && (found[i].empty() || isDecrypted)) {
                found[i] = path;
            }
        }
    }
    return found;
}

bool isGenerated(std::string_view text) {
    return lower(text.substr(0, text.find('\n'))).find("generated by dummygen") != std::string::npos;
}

GeneratorResult generate(const GeneratorInput& input, const GeneratorProgress& progress) {
    ProgressCounter counter(progress, input);
    const std::unique_ptr<World> game = loadWorld(input.game, counter);
    const std::unique_ptr<World> udk = loadWorld(input.udk, counter);
    game->setFallback(udk.get());
    udk->ignore(input.generatedBefore);

    // One world for each, because older dummies can be in several versions
    std::vector<std::unique_ptr<World>> older;
    std::vector<World*> olderPointers;
    Comments comments;
    for (const std::filesystem::path& path : input.comments) {
        older.push_back(loadWorld({ path }, counter));
        olderPointers.push_back(older.back().get());
        older.back()->addCommentsTo(comments);
    }
    game->addCommentsTo(comments);

    std::unordered_set<std::string> dropped;
    if (!input.filter.isEmpty()) {
        for (const std::unique_ptr<Package>& package : game->packages()) {
            for (const Object& object : package->exports()) {
                if (object.className == "Class" && input.filter.drops(object.name)) {
                    dropped.insert(lower(object.name));
                }
            }
        }
    }

    Target target(*game, *udk, dropped);
    Writer writer(*game, &target, comments, olderPointers);
    GeneratorResult result;
    const auto addFile = [&result](const std::string& package, const std::string& name, const std::string& text) {
        result.files.push_back({ package, name, replaced(text, "\n", "\r\n") });
        };
    OrderedMap<int> classCounts;
    std::size_t done = 0;
    for (const auto& [key, c] : target.written()) {
        const std::string& package = c->object->package->title();
        ++classCounts[package];
        try {
            addFile(package, c->name(), writer.writeClass(c));
            ++result.classCount;
        }
        catch (const PackageError& e) {
            result.failures.push_back(c->object->path + ": " + e.what());
        }
        counter.classWritten(++done, target.written().size());
    }
    OrderedMap<std::vector<Field*>> moved;
    for (const auto& [key, field] : target.moved()) {
        moved[field->object->package->title()].push_back(field);
    }
    std::vector<std::string> typesClasses;
    for (const auto& [package, fields] : moved) {
        typesClasses.push_back(target.typesName(package));
        addFile(package, typesClasses.back(), writer.writeTypes(package, fields));
    }
    result.removedCount = int(target.filtered().size());

    // ---------- the report ----------

    std::vector<std::string> lines;
    lines.push_back("Generated classes: " + std::to_string(result.classCount));
    std::vector<OrderedMap<int>::Entry> counts(classCounts.begin(), classCounts.end());
    std::sort(counts.begin(), counts.end());
    for (const auto& [package, count] : counts) {
        lines.push_back("  " + package + ": " + std::to_string(count));
    }
    if (!input.filter.isEmpty()) {
        reportFilter(lines, input.filter, target, writer);
    }
    if (!target.moved().empty()) {
        lines.push_back("  " + std::to_string(target.moved().size()) + " enums and structs moved to " + join(typesClasses, ", "));
    }

    OrderedMap<std::string> problems;
    for (const auto& [path, error] : game->errors()) {
        problems[path] = error;
    }
    for (const auto& [path, error] : target.unreadable()) {
        problems[path] = error;
    }
    for (const auto& [path, parent] : target.lostParents()) {
        problems[path] = "its parent class " + parent + " could not be found, so its functions and default values are not reliable";
    }
    for (const auto& [path, error] : problems) {
        result.failures.push_back(path + ": " + error);
    }
    // Dummies are compared to these. Without them, functions that UDK already has could be written again
    for (const auto& [path, error] : udk->errors()) {
        const std::string* known = problems.find(path);
        if (!known || *known != error) {
            result.failures.push_back("UDK's " + path + ": " + error);
        }
    }
    reportList(lines, "Objects that could not be read or written", result.failures);
    std::vector<std::string> orphans;
    for (const auto& [name, parent] : target.orphans()) {
        orphans.push_back(name + " extends " + parent);
    }
    reportList(lines, "Classes that cannot be compiled because their parent class is missing", orphans);
    for (const std::string& note : target.untangled()) {
        lines.push_back("Circular dependency resolved: " + note);
    }
    for (const std::vector<std::string>& circle : target.circles()) {
        lines.push_back("Unresolved circular dependency: " + join(circle, " > "));
    }
    if (!target.elsewhere().empty()) {
        lines.push_back("Omitted because UDK contains a class of the same name in another package: " + join(target.elsewhere(), ", "));
    }
    reportLeftOut(lines, writer.leftOut());
    result.report = join(lines, "\n") + "\n";
    return result;
}

}
