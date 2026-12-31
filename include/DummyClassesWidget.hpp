#pragma once

#include <QButtonGroup>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include "ClassSets.hpp"
#include "ClassTasks.hpp"
#include "CoreDecryption.hpp"
#include "CorePackages.hpp"
#include "icons.hpp"
#include "UdkFolder.hpp"

// The content of the plugin's tab: choose which classes to generate, and what to do with them. ClassTasks does the work.
// Other plugins can use the same one, so what it reports is not always about the folders in the tab.
class DummyClassesWidget : public QWidget {
    Q_OBJECT
public:
    explicit DummyClassesWidget(ClassTasks& tasks, QWidget* parent = nullptr);

    // Looks for what has changed outside of the plugin. Called every time that the tab is opened
    void refresh();

    // Whether anything runs, including the decryption
    bool isBusy() const;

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
    void setUdkFolder(const QString& folder);
    void updateUdkFolder();
    void updateInstalled();
    void onSaveChecklistClicked();

    void onGenerateClicked();
    void onInstallClicked();
    void onRebuildClicked();
    void onCancelClicked();
    void onTaskStarted(ClassTasks::Task task, const QString& activity);
    void onProgressed(int percent);

    void addTo(QHBoxLayout* buttons, QVBoxLayout* section, Task& task);
    void startTask(Task& task, const QString& activity, bool isCancelable);
    void finishTask(bool succeeded, const QString& result);

    void updateState();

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
    QString mSharedUdk;    // The toolkit's folder when it was last read or written
    QLineEdit mUdkEdit;
    QPushButton mUdkButton;
    QLabel mUdkStatus;
    QString mUdkProblem;
    InstalledClasses mInstalled;
    QPushButton mInstallButton;
    QPushButton mRebuildButton;
    Task mUdkTask;    // Installing or rebuilding

    // Work in the background
    ClassTasks& mTasks;
    Task* mActiveTask = nullptr;    // Null when nothing runs
};
