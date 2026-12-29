#pragma once

#include <QButtonGroup>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QWidget>

#include <functional>
#include <memory>

#include "ClassSets.hpp"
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
    QGroupBox* createGameBox();
    QGroupBox* createClassesBox();
    QGroupBox* createUdkBox();
    QGroupBox* createStatusBox();

    const ClassSetInfo& classSet() const;
    void updateClassSet();
    void updateInstalled();
    void onSaveChecklistClicked();

    void onGenerateClicked();
    void onInstallClicked();
    void onRebuildClicked();
    void onCancelClicked();
    void runInBackground(const QString& activity, const std::function<QString()>& work, const std::function<void()>& succeeded);

    void updateState();
    bool isBusy() const;

    // Game
    QLineEdit mGameEdit;
    QPushButton mGameButton;
    QLabel mGameStatus;
    QString mMissingPackages;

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
    QLabel mGenerateHint;

    // UDK
    QLineEdit mUdkEdit;
    QPushButton mUdkButton;
    QLabel mUdkStatus;
    QString mUdkProblem;
    InstalledClasses mInstalled;
    QPushButton mInstallButton;
    QPushButton mRebuildButton;
    QLabel mInstallHint;

    // Work in the background
    QProgressBar mProgress;
    QPushButton mCancelButton;
    QLabel mStatus;
    QString mActivity;    // Empty when nothing runs
    QString mSummary;     // What came out of the last run
    std::unique_ptr<QThread> mWorker;
    UdkBuild mBuild;
};
