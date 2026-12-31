#include "DummyClassesWidget.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QMessageBox>
#include <QSettings>

#include <exception>
#include <initializer_list>
#include <utility>

#include "Generator.hpp"
#include "PluginManifest.hpp"
#include "ToolkitPaths.hpp"

namespace {

const int PACKAGES_PER_ROW = 3;

// Not next to the DLL, because the toolkit deletes that folder when it updates the plugin.
QSettings settings() {
    return QSettings("RLMM", PluginManifest::ID);
}

// Earlier versions had a UDK folder of their own
void moveUdkSetting() {
    const QString folder = settings().value("udk").toString();
    if (ToolkitPaths::read(ToolkitPaths::UDK).isEmpty() && UdkFolder(folder).problem().isEmpty()) {
        ToolkitPaths::write(ToolkitPaths::UDK, folder);
    }
    settings().remove("udk");
}

// Where RLUPKTool saves decrypted packages, or an empty string if it was never used
QString decryptedPackagesFolder() {
    return QSettings("RLMM", "RLUPKTool").value("output").toString();
}

// A path that can be typed or browsed for
QHBoxLayout* createPathRow(const QString& icon, const QString& tip, std::initializer_list<QWidget*> widgets) {
    auto* label = new IconLabel(icon);
    label->setToolTip(tip);

    auto* row = new QHBoxLayout();
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(label);
    for (QWidget* widget : widgets) {
        row->addWidget(widget, qobject_cast<QLineEdit*>(widget) ? 1 : 0);
    }
    return row;
}

// The icon and the tooltip for a package
std::pair<QString, QString> describe(CorePackages::State state) {
    switch (state) {
    case CorePackages::State::Ready:
        return { "shape/check-tick", "Ready" };
    case CorePackages::State::Encrypted:
        return { "action/lock", "Encrypted" };
    case CorePackages::State::Compressed:
        return { "misc/warning", "Compressed" };
    case CorePackages::State::Damaged:
        return { "misc/warning", "Invalid" };
    case CorePackages::State::Missing:
        break;
    }
    return { "action/close", "Missing" };
}

}

DummyClassesWidget::DummyClassesWidget(ClassTasks& tasks, QWidget* parent) :
    QWidget(parent),
    mTasks(tasks)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(createPackagesBox());
    layout->addWidget(createClassesBox());
    layout->addWidget(createUdkBox());
    layout->addStretch();

    connect(&mDecryption, &CoreDecryption::progressed, this, &DummyClassesWidget::onProgressed);
    connect(&mDecryption, &CoreDecryption::finished, this, &DummyClassesWidget::onDecryptionFinished);
    connect(&mDecryption, &CoreDecryption::availabilityChanged, this, &DummyClassesWidget::updateState);
    connect(&mTasks, &ClassTasks::started, this, &DummyClassesWidget::onTaskStarted);
    connect(&mTasks, &ClassTasks::activityChanged, this, [this](const QString& activity) { mActiveTask->status.setText(activity); });
    connect(&mTasks, &ClassTasks::progressed, this, &DummyClassesWidget::onProgressed);
    connect(&mTasks, &ClassTasks::finished, this, &DummyClassesWidget::finishTask);

    moveUdkSetting();
    updateClassSet();
    refresh();
}

void DummyClassesWidget::refresh() {
    if (isBusy()) {
        return;
    }

    updateUdkFolder();
    updatePackages();
    updateInstalled();
    updateState();
}

// ---------- Core UPKs ----------

QGroupBox* DummyClassesWidget::createPackagesBox() {
    mPackagesEdit.setPlaceholderText("Folder containing the decrypted and decompressed Core UPKs");
    mPackagesEdit.setText(settings().value("packages").toString());
    mPackagesButton.setText("Browse...");
    connect(&mPackagesEdit, &QLineEdit::editingFinished, this, [this]() {
        settings().setValue("packages", mPackagesEdit.text());
        refresh();
        });
    connect(&mPackagesButton, &QPushButton::clicked, this, [this]() {
        const QString folder = QFileDialog::getExistingDirectory(this, "Select Core UPK Folder", mPackagesEdit.text());
        if (!folder.isEmpty()) {
            mPackagesEdit.setText(QDir::toNativeSeparators(folder));
            settings().setValue("packages", mPackagesEdit.text());
            refresh();
        }
        });

    mDecryptButton.setText("Decrypt with RLUPKTool");
    mDecryptButton.setIcon(toolkitIcon("action/unlock"));
    connect(&mDecryptButton, &QPushButton::clicked, this, &DummyClassesWidget::onDecryptClicked);

    auto* packages = new QGridLayout();
    for (int i = 0; i < int(dummygen::gamePackages().size()); ++i) {
        auto* icon = new IconLabel(describe(CorePackages::State::Missing).first);
        auto* label = new QLabel(QString::fromStdString(dummygen::gamePackages()[i]));
        auto* package = new QHBoxLayout();
        package->addWidget(icon);
        package->addWidget(label, 1);
        packages->addLayout(package, i / PACKAGES_PER_ROW, i % PACKAGES_PER_ROW);
        packages->setColumnStretch(i % PACKAGES_PER_ROW, 1);
        mPackageIcons.append(icon);
        mPackageLabels.append(label);
    }

    auto* box = new QGroupBox("Core UPKs");
    auto* layout = new QVBoxLayout(box);
    layout->addLayout(createPathRow("file/folder", "Folder", { &mPackagesEdit, &mPackagesButton }));
    auto* work = new QHBoxLayout();
    layout->addLayout(work);
    layout->addLayout(packages);
    addTo(work, layout, mDecryptTask);
    work->addWidget(&mDecryptTask.cancelButton);    // Moves it to the end
    work->addWidget(&mDecryptButton);               // Below Browse
    return box;
}

// Shows which of the packages are there, and if they are decrypted and decompressed.
void DummyClassesWidget::updatePackages() {
    if (mPackagesEdit.text().isEmpty()) {
        mPackagesEdit.setText(decryptedPackagesFolder());
    }
    mPackages.scan(mPackagesEdit.text());
    for (int i = 0; i < mPackages.packages().size(); ++i) {
        const CorePackages::Package& package = mPackages.packages()[i];
        const auto [icon, text] = describe(package.state);
        const QString path = QDir::toNativeSeparators(QString::fromStdWString(package.path.wstring()));
        const QString tip = path.isEmpty() ? text : text + "\n" + path;
        mPackageIcons[i]->setIcon(icon);
        mPackageIcons[i]->setToolTip(tip);
        mPackageLabels[i]->setToolTip(tip);
    }
    mDecryption.setPreferredFolder(mPackages.isReady() ? QString() : mPackagesEdit.text());
}

void DummyClassesWidget::onDecryptClicked() {
    startTask(mDecryptTask, {}, true);
    const QString error = mDecryption.start();
    if (!error.isEmpty()) {
        finishTask(false, error);
    }
}

// RLUPKTool logs what it does, including failures.
void DummyClassesWidget::onDecryptionFinished(bool succeeded, const QString& result) {
    if (succeeded) {
        mPackagesEdit.setText(QDir::toNativeSeparators(mDecryption.outputFolder()));
        settings().setValue("packages", mPackagesEdit.text());
    }
    finishTask(succeeded, succeeded ? QString() : result);    // The icons show the rest
}

// ---------- classes ----------

QGroupBox* DummyClassesWidget::createClassesBox() {
    auto* sets = new QHBoxLayout();
    sets->setSpacing(0);
    sets->setAlignment(Qt::AlignLeft);
    const QString saved = settings().value("set", "Recommended").toString();
    for (int i = 0; i < classSets().size(); ++i) {
        const ClassSetInfo& info = classSets()[i];
        auto* button = new QPushButton(toolkitIcon(info.icon), info.name);
        button->setToolTip(info.description);
        button->setCheckable(true);
        button->setChecked(info.name == saved || i == 0);    // The group unchecks the first one again
        connect(button, &QPushButton::toggled, this, [this](bool on) {
            if (on) {
                settings().setValue("set", classSet().name);
                updateClassSet();
                updateState();
            }
            });
        mSetButtons.addButton(button, i);
        sets->addWidget(button);
    }

    mChecklistEdit.setPlaceholderText("CSV checklist with the columns Extraneous and Class");
    mChecklistEdit.setText(settings().value("checklist").toString());
    mChecklistButton.setText("Browse...");
    mSaveChecklistButton.setText("New...");
    mSaveChecklistButton.setToolTip("Save Recommended list to CSV");
    connect(&mChecklistEdit, &QLineEdit::editingFinished, this, [this]() {
        settings().setValue("checklist", mChecklistEdit.text());
        updateClassSet();
        updateState();
        });
    connect(&mChecklistButton, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, "Select Checklist", mChecklistEdit.text(), "CSV files (*.csv);;All files (*)");
        if (!path.isEmpty()) {
            mChecklistEdit.setText(QDir::toNativeSeparators(path));
            settings().setValue("checklist", mChecklistEdit.text());
            updateClassSet();
            updateState();
        }
        });
    connect(&mSaveChecklistButton, &QPushButton::clicked, this, &DummyClassesWidget::onSaveChecklistClicked);
    mChecklistRow.setLayout(createPathRow("file/file-text", "Checklist", { &mChecklistEdit, &mChecklistButton, &mSaveChecklistButton }));

    mOutputEdit.setPlaceholderText("Output folder for the generated classes");
    mOutputEdit.setText(settings().value("output").toString());
    mOutputButton.setText("Browse...");
    connect(&mOutputEdit, &QLineEdit::textChanged, this, [this]() {
        settings().setValue("output", mOutputEdit.text());
        updateState();
        });
    connect(&mOutputEdit, &QLineEdit::editingFinished, this, &DummyClassesWidget::refresh);
    connect(&mOutputButton, &QPushButton::clicked, this, [this]() {
        const QString folder = QFileDialog::getExistingDirectory(this, "Select Output Folder", mOutputEdit.text());
        if (!folder.isEmpty()) {
            mOutputEdit.setText(QDir::toNativeSeparators(folder));
            refresh();
        }
        });

    mGenerateButton.setText("Generate");
    mGenerateButton.setDefault(true);
    connect(&mGenerateButton, &QPushButton::clicked, this, &DummyClassesWidget::onGenerateClicked);
    auto* work = new QHBoxLayout();
    work->addWidget(&mGenerateButton);

    mSetDescription.setWordWrap(true);
    auto* box = new QGroupBox("Classes");
    auto* layout = new QVBoxLayout(box);
    layout->addLayout(sets);
    layout->addWidget(&mSetDescription);
    layout->addWidget(&mChecklistRow);
    layout->addLayout(createPathRow("file/folder", "Folder", { &mOutputEdit, &mOutputButton }));
    layout->addLayout(work);
    addTo(work, layout, mGenerateTask);
    return box;
}

const ClassSetInfo& DummyClassesWidget::classSet() const {
    return classSets()[qMax(0, mSetButtons.checkedId())];
}

// Shows what the chosen set is, and how many classes it has.
void DummyClassesWidget::updateClassSet() {
    for (QAbstractButton* button : mSetButtons.buttons()) {
        static_cast<QPushButton*>(button)->setDefault(button->isChecked());    // The toolkit makes these green
    }
    const ClassSetInfo& info = classSet();
    const bool isCustom = info.set == ClassSet::Custom;
    mChecklistRow.setVisible(isCustom);
    mChecklistProblem.clear();
    QString count;
    if (isCustom && mChecklistEdit.text().isEmpty()) {
        mChecklistProblem = "Select or create a checklist";
    }
    else {
        try {
            const dummygen::ClassFilter filter = loadClassFilter(info.set, mChecklistEdit.text());
            const std::size_t listed = filter.listed().size();
            if (listed > 0) {
                count = QString(" (%L1 classes)").arg(listed - filter.droppedCount());
            }
        }
        catch (const std::exception& e) {
            mChecklistProblem = "Invalid checklist: " + QString::fromUtf8(e.what());
        }
    }
    mSetDescription.setText(info.description + count);
}

void DummyClassesWidget::onSaveChecklistClicked() {
    const QString path = QFileDialog::getSaveFileName(this, "Save Checklist", "classes.csv", "CSV files (*.csv)");
    if (path.isEmpty()) {
        return;    // Canceled
    }
    const QByteArray list = recommendedChecklist();
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(list) != list.size() || !file.flush()) {
        QMessageBox::warning(this, "Save Checklist", "The checklist could not be saved: " + file.errorString());
        return;
    }
    mChecklistEdit.setText(QDir::toNativeSeparators(path));
    settings().setValue("checklist", mChecklistEdit.text());
    updateClassSet();
    updateState();
}

// ---------- UDK ----------

QGroupBox* DummyClassesWidget::createUdkBox() {
    mUdkEdit.setPlaceholderText("UDK installation folder, e.g. C:\\UDK\\Custom");
    mUdkButton.setText("Browse...");
    connect(&mUdkEdit, &QLineEdit::editingFinished, this, [this]() { setUdkFolder(mUdkEdit.text()); });
    connect(&mUdkButton, &QPushButton::clicked, this, [this]() {
        const QString folder = QFileDialog::getExistingDirectory(this, "Select UDK Folder", mUdkEdit.text());
        if (!folder.isEmpty()) {
            setUdkFolder(QDir::toNativeSeparators(folder));
        }
        });

    mInstallButton.setText("Install");
    mInstallButton.setIcon(toolkitIcon("action/download"));
    mInstallButton.setToolTip("Replace UDK's Dummy Classes with the generated classes and update DefaultEngine.ini");
    connect(&mInstallButton, &QPushButton::clicked, this, &DummyClassesWidget::onInstallClicked);
    mRebuildButton.setText("Rebuild UDK");
    mRebuildButton.setIcon(toolkitIcon("action/build"));
    mRebuildButton.setToolTip("Recompile all of UDK's scripts. UDK must be closed");
    connect(&mRebuildButton, &QPushButton::clicked, this, &DummyClassesWidget::onRebuildClicked);
    auto* work = new QHBoxLayout();
    work->addWidget(&mInstallButton);
    work->addWidget(&mRebuildButton);

    auto* box = new QGroupBox("UDK");
    auto* layout = new QVBoxLayout(box);
    layout->addLayout(createPathRow("file/folder", "Folder", { &mUdkEdit, &mUdkButton }));
    layout->addWidget(&mUdkStatus);
    layout->addLayout(work);
    addTo(work, layout, mUdkTask);
    return box;
}

void DummyClassesWidget::setUdkFolder(const QString& folder) {
    mUdkEdit.setText(folder);
    // The toolkit and other plugins only get folders that work
    if (folder.isEmpty() || UdkFolder(folder).problem().isEmpty()) {
        ToolkitPaths::write(ToolkitPaths::UDK, folder);
        mSharedUdk = ToolkitPaths::read(ToolkitPaths::UDK);
    }
    refresh();
}

// Shows the toolkit's folder if it was changed on the Home tab or by another plugin.
void DummyClassesWidget::updateUdkFolder() {
    const QString folder = ToolkitPaths::read(ToolkitPaths::UDK);
    if (folder != mSharedUdk) {
        mSharedUdk = folder;
        mUdkEdit.setText(QDir::toNativeSeparators(folder));
    }
}

// Shows which classes UDK has, and how they compare to the generated ones.
void DummyClassesWidget::updateInstalled() {
    const UdkFolder udk(mUdkEdit.text());
    mUdkProblem = udk.problem();
    mInstalled = {};
    if (!mUdkProblem.isEmpty()) {
        mUdkStatus.setText(mUdkProblem);
        return;
    }

    mInstalled = udk.installedClasses();
    QStringList details;
    if (mInstalled.changedCount > 0) {
        details.append(QString("Files modified since installation: %L1").arg(mInstalled.changedCount));
    }
    const ClassRecord generated = ClassRecord::load(mOutputEdit.text());
    if (mInstalled.source == InstalledClasses::Source::Plugin && generated.isValid()) {
        const ClassRecord::Difference difference = generated.differenceTo(mInstalled.record);
        details.append(difference.isEmpty() ? "Identical to the generated classes"
            : QString("Differences in the generated classes: %L1 added, %L2 modified, %L3 removed")
                .arg(difference.added).arg(difference.changed).arg(difference.removed));
    }
    if (!mInstalled.isInIni) {
        details.append("DefaultEngine.ini does not list the packages");
    }
    if (!mInstalled.isCompiled) {
        details.append("UDK must be rebuilt");
    }
    mUdkStatus.setText("Installed: " + mInstalled.description + (details.isEmpty() ? "" : "\n" + details.join(". ")));
}

// ---------- work ----------

// The progress bar goes next to the buttons that start the work, and the status below them.
void DummyClassesWidget::addTo(QHBoxLayout* buttons, QVBoxLayout* section, Task& task) {
    task.cancelButton.setText("Cancel");
    connect(&task.cancelButton, &QPushButton::clicked, this, &DummyClassesWidget::onCancelClicked);
    buttons->addWidget(&task.cancelButton);
    buttons->addWidget(&task.progress, 1);

    task.status.setWordWrap(true);
    section->addWidget(&task.status);
}

void DummyClassesWidget::onGenerateClicked() {
    // Files can have changed since the tab was opened
    updateClassSet();
    refresh();
    if (!mGenerateButton.isEnabled()) {
        return;
    }

    ClassTasks::Selection selection;
    selection.packages = mPackages.paths();
    selection.set = classSet();
    selection.checklist = mChecklistEdit.text();
    selection.udk = mUdkEdit.text();
    selection.output = mOutputEdit.text();
    mTasks.generate(selection);
}

void DummyClassesWidget::onInstallClicked() {
    refresh();
    if (!mInstallButton.isEnabled()) {
        return;
    }
    if (mInstalled.isWorthKeeping()) {
        QMessageBox question(QMessageBox::Question, "Install Dummy Classes", "Replace UDK's Dummy Classes?", QMessageBox::Cancel, this);
        question.setInformativeText("Installed: " + mInstalled.description + "\n\n" + (mInstalled.changedCount > 0 ? "Modified files" : "The existing classes")
            + " will be backed up to Development\\DummyClassesBackup. UDK must be closed during installation.");
        const QPushButton* install = question.addButton("Install", QMessageBox::AcceptRole);
        question.exec();
        if (question.clickedButton() != install) {
            return;
        }
    }

    mTasks.install(mOutputEdit.text(), mUdkEdit.text());
}

void DummyClassesWidget::onRebuildClicked() {
    mTasks.rebuild(mUdkEdit.text());
}

// Other plugins can also start tasks, with other folders than those in the tab.
void DummyClassesWidget::onTaskStarted(ClassTasks::Task task, const QString& activity) {
    startTask(task == ClassTasks::Task::Generate ? mGenerateTask : mUdkTask, activity, task != ClassTasks::Task::Install);
}

void DummyClassesWidget::onProgressed(int percent) {
    if (mActiveTask) {
        mActiveTask->progress.setValue(percent);
    }
}

void DummyClassesWidget::onCancelClicked() {
    mActiveTask->cancelButton.setEnabled(false);
    if (mActiveTask == &mDecryptTask) {
        mDecryption.cancel();
    }
    else {
        mTasks.cancel();
    }
}

void DummyClassesWidget::startTask(Task& task, const QString& activity, bool isCancelable) {
    mActiveTask = &task;
    task.result.clear();
    task.status.setText(activity);
    task.progress.setValue(0);
    updateState();
    task.cancelButton.setEnabled(isCancelable);
}

void DummyClassesWidget::finishTask(bool succeeded, const QString& result) {
    mActiveTask->result = result;
    if (succeeded) {
        mActiveTask->progress.setValue(100);
    }
    else {
        mActiveTask->progress.reset();
    }
    mActiveTask = nullptr;
    refresh();
}

// ---------- state ----------

bool DummyClassesWidget::isBusy() const {
    return mActiveTask != nullptr;
}

// Enables what can be used, and says what is missing.
void DummyClassesWidget::updateState() {
    const bool busy = isBusy();
    for (QWidget* widget : std::initializer_list<QWidget*>{ &mPackagesEdit, &mPackagesButton, &mUdkEdit, &mUdkButton,
        &mChecklistRow, &mOutputEdit, &mOutputButton }) {
        widget->setEnabled(!busy);
    }
    for (QAbstractButton* button : mSetButtons.buttons()) {
        button->setEnabled(!busy);
    }
    mDecryptTask.cancelButton.setEnabled(false);    // startTask() enables that of the task
    mGenerateTask.cancelButton.setEnabled(false);
    mUdkTask.cancelButton.setEnabled(false);
    mDecryptTask.status.setText(mDecryptTask.result);
    mDecryptTask.status.setVisible(!mDecryptTask.result.isEmpty());
    const QString decryptProblem = mDecryption.problem();
    mDecryptButton.setEnabled(!busy && decryptProblem.isEmpty());
    mDecryptButton.setToolTip(!decryptProblem.isEmpty() ? decryptProblem : QString("Decrypt the Core UPKs in %1 and save them to %2")
        .arg(QDir::toNativeSeparators(mDecryption.inputFolder()), QDir::toNativeSeparators(mDecryption.outputFolder())));
    if (busy) {
        mGenerateButton.setEnabled(false);
        mInstallButton.setEnabled(false);
        mRebuildButton.setEnabled(false);
        return;
    }

    QString missing;
    if (!mPackages.isReady()) {
        missing = "Decrypted and decompressed Core UPKs are required";
    }
    else if (!mUdkProblem.isEmpty()) {
        missing = "A UDK folder is required to determine missing classes";
    }
    else if (!mChecklistProblem.isEmpty()) {
        missing = mChecklistProblem;
    }
    else if (mOutputEdit.text().isEmpty()) {
        missing = "Select an output folder";
    }
    mGenerateButton.setEnabled(missing.isEmpty());
    mGenerateTask.status.setText(missing.isEmpty() ? mGenerateTask.result : missing);

    const bool hasGenerated = ClassRecord::load(mOutputEdit.text()).isValid();
    mInstallButton.setEnabled(hasGenerated && mUdkProblem.isEmpty());
    mUdkTask.status.setText(hasGenerated || !mUdkTask.result.isEmpty() ? mUdkTask.result : "No generated classes to install");
    mRebuildButton.setEnabled(mUdkProblem.isEmpty() && !UdkFolder(mUdkEdit.text()).compiler().isEmpty());
}
