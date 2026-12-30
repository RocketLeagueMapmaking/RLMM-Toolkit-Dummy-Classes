#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <memory>

#include "RLMMInterface.hpp"

class ClassTasks;
class DummyClassesWidget;

// What RLMM Toolkit loads. RLMMInterface.hpp explains when it calls what.
//
// Other plugins can use everything that is Q_INVOKABLE and the signals, on the UI thread. They only know this as a
// QObject, and find these by name. So do not rename them, and do not change their parameters.
class DummyClasses : public QObject, public RLMMInterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID RLMMInterface_iid)
    Q_INTERFACES(RLMMInterface)

public:
    DummyClasses();
    ~DummyClasses();

    QVariantMap manifest() const override;
    QWidget* start() override;
    void tabOpened() override;
    void stop() override;

    // What generateClasses() can generate, such as Recommended. Without Custom, which needs a checklist
    Q_INVOKABLE QStringList classSetNames() const;

    // The next three run in the background, one at a time, including those of the tab. They return why they cannot
    // start, or an empty string. In that case, taskFinished() follows.
    //
    // Generates classes from the Core UPKs in a folder, which have to be decrypted and decompressed. UDK is not modified.
    Q_INVOKABLE QString generateClasses(const QString& packagesFolder, const QString& udk, const QString& classSet, const QString& outputFolder);

    // Replaces the classes in UDK with those in the output folder, and updates DefaultEngine.ini. Backs up modified and
    // older classes without asking. Cannot be canceled.
    Q_INVOKABLE QString installClasses(const QString& outputFolder, const QString& udk);

    // Recompiles all scripts. If UDK has Dummy Classes that DefaultEngine.ini does not list, this adds them first.
    Q_INVOKABLE QString rebuildUdk(const QString& udk);

    // Does not wait, taskFinished() still follows. Does not cancel what the tab has started.
    Q_INVOKABLE void cancelTask();

signals:
    // Only for tasks of other plugins, not for the tab
    void taskProgress(int percent, const QString& activity);
    void taskFinished(bool succeeded, const QString& result);

private:
    QString startTask(const QString& udk, const std::function<QString()>& start);
    void finishTask(bool succeeded, const QString& result);

    // These only exist between start() and stop(). The widget uses the tasks.
    std::unique_ptr<ClassTasks> mTasks;
    std::unique_ptr<DummyClassesWidget> mWidget;

    // The task of another plugin
    bool mIsRunning = false;
    int mPercent = 0;
    QString mActivity;
};
