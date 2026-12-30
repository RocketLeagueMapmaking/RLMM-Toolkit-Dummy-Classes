#pragma once

#include <QMap>
#include <QObject>
#include <QString>
#include <QThread>

#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

#include "ClassSets.hpp"
#include "Progress.hpp"
#include "UdkBuild.hpp"

// Generates and installs classes, and rebuilds UDK. It does not use widgets, so it also works without the tab.
//
// Everything runs in the background, one task at a time. Use it on one thread that has an event loop, such as the UI
// thread. finished() follows every start, and the next task can be started in response.
class ClassTasks : public QObject {
    Q_OBJECT
public:
    enum class Task { Generate, Install, Rebuild };

    struct Selection {
        std::vector<std::filesystem::path> packages;    // The Core UPKs
        ClassSetInfo set;
        QString checklist;    // Only for Custom
        QString udk;
        QString output;
    };

    explicit ClassTasks(QObject* parent = nullptr);
    ~ClassTasks();    // Cancels, and waits for the end

    bool isRunning() const { return mIsRunning; }

    // The caller has to check that the folders can be used
    void generate(const Selection& selection);
    void install(const QString& output, const QString& udk);    // Cannot be canceled, that would leave UDK with half of them
    void rebuild(const QString& udk);

    void cancel();    // Does not wait, finished() still follows

signals:
    void started(ClassTasks::Task task, const QString& activity);
    void activityChanged(const QString& activity);
    void progressed(int percent);    // Also from the worker
    void finished(bool succeeded, const QString& result);

private:
    void start(Task task, const QString& activity);
    void finish(bool succeeded, const QString& result);
    void runInBackground(const std::function<QString()>& work, const std::function<QString()>& succeeded);
    Progress progressBetween(int start, int end, bool isCancelable = true);
    void onBuildPackageStarted(const QString& name);

    Task mTask = Task::Generate;    // The current or the last one
    bool mIsRunning = false;
    std::unique_ptr<QThread> mWorker;
    UdkBuild mBuild;
    QMap<QString, int> mBuildCounts;    // Source files of each package that is not compiled yet
    int mBuildTotal = 0;
    int mBuildDone = 0;
};
