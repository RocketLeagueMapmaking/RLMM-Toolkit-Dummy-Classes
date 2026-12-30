#pragma once

#include <QButtonGroup>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <memory>

#include "ClassSets.hpp"
#include "CoreDecryption.hpp"
#include "CorePackages.hpp"
#include "icons.hpp"
#include "UdkBuild.hpp"
#include "UdkFolder.hpp"

// The content of the plugin's tab: choose which classes to generate, and generate them in the background.
class DummyClassesWidget : public QWidget {
    Q_OBJECT
public:
    explicit DummyClassesWidget(QWidget* parent = nullptr);
    ~DummyClassesWidget();

    // Looks for what has changed outside of the plugin. Called every time that the tab is opened
    void refresh();

signals:
    void progressed(int percent);    // From the worker

private:
    // What a section shows about its work in the background
    struct Task {
        QProgressBar progress;
        QPushButton cancelButton;
        QLabel status;
        QString result;    // Of the last run
    };

    QGroupBox* createPackagesBox();
    QGroupBox* createClassesBox();
    QGroupBox* createUdkBox();

    void updatePackages();
    void onDecryptClicked();
    void onDecryptionFinished(bool succeeded, const QString& result);

    const ClassSetInfo& classSet() const;
    void updateClassSet();
    void updateInstalled();
    void onSaveChecklistClicked();

    void onGenerateClicked();
    void onInstallClicked();
    void onRebuildClicked();
    void onCancelClicked();
    void onBuildPackageStarted(const QString& name);

    void addTo(QHBoxLayout* buttons, QVBoxLayout* section, Task& task);
    void startTask(Task& task, const QString& activity, bool isCancelable);
    void finishTask(bool succeeded, const QString& result);
    void runInBackground(const std::function<QString()>& work, const std::function<QString()>& succeeded);
    Progress progressBetween(int start, int end, bool isCancelable = true);

    void updateState();
    bool isBusy() const;

    // Core UPKs
    CorePackages mPackages;
    QLineEdit mPackagesEdit;
    QPushButton mPackagesButton;
    QList<IconLabel*> mPackageIcons;     // In the order of the packages
    QList<QLabel*> mPackageLabels;
    CoreDecryption mDecryption;
    QPushButton mDecryptButton;
    Task mDecryptTask;

    // Classes
    QButtonGroup mSetButtons;    // The IDs are positions in classSets()
    QLabel mSetDescription;
    QWidget mChecklistRow;
    QLineEdit mChecklistEdit;
    QPushButton mChecklistButton;
    QPushButton mSaveChecklistButton;
    QString mChecklistProblem;
    QLineEdit mOutputEdit;
    QPushButton mOutputButton;
    QPushButton mGenerateButton;
    Task mGenerateTask;

    // UDK
    QLineEdit mUdkEdit;
    QPushButton mUdkButton;
    QLabel mUdkStatus;
    QString mUdkProblem;
    InstalledClasses mInstalled;
    QPushButton mInstallButton;
    QPushButton mRebuildButton;
    Task mUdkTask;    // Installing or rebuilding

    // Work in the background
    Task* mActiveTask = nullptr;    // Null when nothing runs
    std::unique_ptr<QThread> mWorker;
    UdkBuild mBuild;
    QMap<QString, int> mBuildCounts;    // Source files of each package that is not compiled yet
    int mBuildTotal = 0;
    int mBuildDone = 0;
};
