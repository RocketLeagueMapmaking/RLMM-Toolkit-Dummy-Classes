#include "ClassTasks.hpp"

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QStringList>

#include <exception>
#include <numeric>

#include "GeneratedClasses.hpp"
#include "Generator.hpp"
#include "PluginManifest.hpp"
#include "UdkFolder.hpp"

namespace {

// What is logged with this is in the toolkit's log (File > View Log)
Q_LOGGING_CATEGORY(pluginLog, PluginManifest::ID)

const int WORKER_STACK_SIZE = 16 * 1024 * 1024;    // The generator follows long chains of classes

// How far the progress of generating is after UDK's sources were searched, and before the files are saved
const int SEARCHED_PERCENT = 30;
const int GENERATED_PERCENT = 60;

std::vector<std::filesystem::path> toPaths(const QStringList& files) {
    std::vector<std::filesystem::path> paths;
    for (const QString& file : files) {
        paths.push_back(QFileInfo(file).filesystemFilePath());
    }
    return paths;
}

QString sentence(QString text) {
    return text.isEmpty() ? text : text.replace(0, 1, text[0].toUpper());
}

}

ClassTasks::ClassTasks(QObject* parent) :
    QObject(parent)
{
    connect(&mBuild, &UdkBuild::packageStarted, this, &ClassTasks::onBuildPackageStarted);
    connect(&mBuild, &UdkBuild::finished, this, &ClassTasks::finish);
}

ClassTasks::~ClassTasks() {
    if (mWorker) {
        mWorker->requestInterruption();
        mWorker->wait();
    }
}

void ClassTasks::generate(const Selection& selection) {
    const UdkFolder udk(selection.udk);
    auto input = std::make_shared<dummygen::GeneratorInput>();
    input->game = selection.packages;
    input->udk = toPaths(udk.scripts());
    input->comments = toPaths(udk.dummyScripts());

    auto summary = std::make_shared<QString>();
    start(Task::Generate, "Generating classes...");
    runInBackground([this, udk, input, output = selection.output, checklist = selection.checklist, set = selection.set, summary]() -> QString {
        input->filter = loadClassFilter(set.set, checklist);
        input->generatedBefore = udk.generatedClasses(progressBetween(0, SEARCHED_PERCENT));
        const Progress generating = progressBetween(SEARCHED_PERCENT, GENERATED_PERCENT);
        const dummygen::GeneratorResult result = dummygen::generate(*input, [&generating](int percent) {
            generating(percent);
            return true;
            });
        const QString error = GeneratedClasses::save(result, set.name, output, progressBetween(GENERATED_PERCENT, 100));
        if (!error.isEmpty()) {
            return error;
        }
        for (const std::string& failure : result.failures) {
            qCWarning(pluginLog).noquote() << "Failed to read:" << QString::fromStdString(failure);
        }
        *summary = QString("Generated %L1 classes (%2)\nRemoved classes shown in %3").arg(result.classCount).arg(set.name)
            .arg(QDir::toNativeSeparators(QDir(output).filePath(GeneratedClasses::REPORT_FILE)));
        qCInfo(pluginLog).noquote() << *summary;
        if (input->comments.empty()) {
            *summary += "\nNo comments or icons found in older Dummy Classes";
        }
        if (!result.failures.empty()) {
            *summary += "\nNot everything could be read, see File > View Log";
        }
        return {};
        }, [summary]() { return *summary; });
}

void ClassTasks::install(const QString& output, const QString& udkFolder) {
    auto udk = std::make_shared<UdkFolder>(udkFolder);
    start(Task::Install, "Installing classes...");
    runInBackground([this, udk, output]() {
        const QString error = udk->install(output, progressBetween(0, 100, false));
        const QString backup = udk->backupPath().isEmpty() ? "" : "\nBackup: " + QDir::toNativeSeparators(udk->backupPath());
        return error.isEmpty() ? QString() : error + backup;
        }, [udk]() {
            QString summary = "Installation complete: " + udk->installedClasses().description;
            if (!udk->backupPath().isEmpty()) {
                summary += "\nBackup: " + QDir::toNativeSeparators(udk->backupPath());
            }
            qCInfo(pluginLog).noquote() << summary;
            return summary;
            });
}

void ClassTasks::rebuild(const QString& udkFolder) {
    const UdkFolder udk(udkFolder);
    mBuildCounts = udk.sourceCounts();
    mBuildTotal = qMax(1, std::accumulate(mBuildCounts.begin(), mBuildCounts.end(), 0));
    mBuildDone = 0;
    start(Task::Rebuild, "Rebuilding UDK...");
    mBuild.start(udk.compiler());
}

// UDK does not say how far it is, only which package it compiles next. The number of files tells about how
// long each of them takes.
void ClassTasks::onBuildPackageStarted(const QString& name) {
    emit activityChanged("Rebuilding UDK: " + name);
    emit progressed(100 * mBuildDone / mBuildTotal);
    mBuildDone += mBuildCounts.take(name.toLower());
}

void ClassTasks::cancel() {
    if (!mIsRunning) {
        return;
    }
    if (mTask == Task::Rebuild) {
        mBuild.cancel();
    }
    else {
        mWorker->requestInterruption();
    }
}

void ClassTasks::start(Task task, const QString& activity) {
    mTask = task;
    mIsRunning = true;
    emit started(task, activity);
}

void ClassTasks::finish(bool succeeded, const QString& result) {
    mIsRunning = false;
    emit finished(succeeded, result);
}

// For a part of the work in the background. It throws if the user has canceled, or if the
// plugin is unloaded.
Progress ClassTasks::progressBetween(int start, int end, bool isCancelable) {
    return [this, start, end, isCancelable](int percent) {
        if (isCancelable && QThread::currentThread()->isInterruptionRequested()) {
            throw dummygen::Canceled();
        }
        emit progressed(start + (end - start) * percent / 100);
        };
}

// The work returns what went wrong, or an empty string. What comes after it runs on the thread of this object, but only
// if nothing went wrong, and returns the result to show.
void ClassTasks::runInBackground(const std::function<QString()>& work, const std::function<QString()>& succeeded) {
    if (mWorker) {
        mWorker->wait();    // It can need a moment after its last signal
    }
    auto error = std::make_shared<QString>();
    mWorker.reset(QThread::create([work, error]() {
        try {
            *error = work();
        }
        catch (const dummygen::Canceled&) {
            *error = "Canceled";
        }
        catch (const std::exception& e) {
            *error = QString::fromLocal8Bit(e.what());
        }
        }));
    mWorker->setStackSize(WORKER_STACK_SIZE);
    connect(mWorker.get(), &QThread::finished, this, [this, error, succeeded]() {
        if (error->isEmpty()) {
            finish(true, succeeded());
        }
        else {
            const QString result = sentence(*error);
            qCWarning(pluginLog).noquote() << result;
            finish(false, result);
        }
        });
    mWorker->start();
}
