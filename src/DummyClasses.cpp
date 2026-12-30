#include "DummyClasses.hpp"

#include "ClassSets.hpp"
#include "ClassTasks.hpp"
#include "CorePackages.hpp"
#include "DummyClassesWidget.hpp"
#include "PluginManifest.hpp"
#include "UdkFolder.hpp"

DummyClasses::DummyClasses() = default;
DummyClasses::~DummyClasses() = default;

// Edit PluginManifest.hpp instead of this
QVariantMap DummyClasses::manifest() const {
    return {
        { "id", PluginManifest::ID },
        { "title", PluginManifest::TITLE },
        { "author", PluginManifest::AUTHOR },
        { "version", PluginManifest::VERSION },
        { "description", PluginManifest::DESCRIPTION },
        { "website", PluginManifest::WEBSITE },
        { "toolkitVersionMin", PluginManifest::TOOLKIT_VERSION_MIN },
        { "icon", PluginManifest::ICON },
    };
}

QWidget* DummyClasses::start() {
    mTasks = std::make_unique<ClassTasks>();
    mWidget = std::make_unique<DummyClassesWidget>(*mTasks);

    // After those of the widget, so that it is up to date if another plugin starts the next task right away
    connect(mTasks.get(), &ClassTasks::started, this, [this](ClassTasks::Task, const QString& activity) {
        mPercent = 0;
        mActivity = activity;
        });
    connect(mTasks.get(), &ClassTasks::activityChanged, this, [this](const QString& activity) { mActivity = activity; });
    connect(mTasks.get(), &ClassTasks::progressed, this, [this](int percent) {
        mPercent = percent;
        if (mIsRunning) {
            emit taskProgress(mPercent, mActivity);
        }
        });
    connect(mTasks.get(), &ClassTasks::finished, this, &DummyClasses::finishTask);
    return mWidget.get();
}

void DummyClasses::tabOpened() {
    mWidget->refresh();
}

void DummyClasses::stop() {
    mWidget.reset();
    mTasks.reset();    // Waits for its thread, but does not report the end
    finishTask(false, "Dummy Classes was closed");
}

// ---------- for other plugins ----------

QStringList DummyClasses::classSetNames() const {
    QStringList names;
    for (const ClassSetInfo& info : classSets()) {
        if (info.set != ClassSet::Custom) {
            names.append(info.name);
        }
    }
    return names;
}

QString DummyClasses::generateClasses(const QString& packagesFolder, const QString& udk, const QString& classSet, const QString& outputFolder) {
    return startTask(udk, [&]() -> QString {
        const int index = int(classSetNames().indexOf(classSet));
        if (index < 0) {
            return "Unknown class set: " + classSet;
        }
        CorePackages packages;
        packages.scan(packagesFolder);
        if (!packages.isReady()) {
            return "Decrypted and decompressed Core UPKs are required";
        }
        if (outputFolder.isEmpty()) {
            return "An output folder is required";
        }
        ClassTasks::Selection selection;
        selection.packages = packages.paths();
        selection.set = classSets()[index];    // Custom is the last one
        selection.udk = udk;
        selection.output = outputFolder;
        mTasks->generate(selection);
        return {};
        });
}

QString DummyClasses::installClasses(const QString& outputFolder, const QString& udk) {
    return startTask(udk, [&]() -> QString {
        if (outputFolder.isEmpty() || !ClassRecord::load(outputFolder).isValid()) {
            return "No generated classes to install";
        }
        mTasks->install(outputFolder, udk);
        return {};
        });
}

QString DummyClasses::rebuildUdk(const QString& udk) {
    return startTask(udk, [&]() -> QString {
        UdkFolder folder(udk);
        if (folder.compiler().isEmpty()) {
            return "UDK.com was not found";
        }
        if (folder.installedClasses().source != InstalledClasses::Source::None) {
            const QString error = folder.updateIni();
            if (!error.isEmpty()) {
                return error;
            }
        }
        mTasks->rebuild(udk);
        return {};
        });
}

void DummyClasses::cancelTask() {
    if (mIsRunning) {
        mTasks->cancel();
    }
}

// Checks what all of them need. A task can already end while it is started, if UDK cannot be run.
QString DummyClasses::startTask(const QString& udk, const std::function<QString()>& start) {
    if (!mTasks) {
        return "Dummy Classes is not running";
    }
    if (mWidget->isBusy()) {
        return "Dummy Classes is already running a task";
    }
    const QString problem = UdkFolder(udk).problem();
    if (!problem.isEmpty()) {
        return problem;
    }
    mIsRunning = true;
    const QString error = start();
    if (!error.isEmpty()) {
        mIsRunning = false;
    }
    return error;
}

void DummyClasses::finishTask(bool succeeded, const QString& result) {
    if (!mIsRunning) {
        return;    // The tab's
    }
    mIsRunning = false;
    emit taskFinished(succeeded, result);
}
