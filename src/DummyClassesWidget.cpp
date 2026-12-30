#include "DummyClassesWidget.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QSettings>

#include <exception>
#include <initializer_list>
#include <memory>
#include <numeric>
#include <utility>

#include "GeneratedClasses.hpp"
#include "Generator.hpp"
#include "PluginManifest.hpp"

namespace {

// What is logged with this is in the toolkit's log (File > View Log)
Q_LOGGING_CATEGORY(pluginLog, PluginManifest::ID)

const int WORKER_STACK_SIZE = 16 * 1024 * 1024;    // The generator follows long chains of classes
const int PACKAGES_PER_ROW = 3;

// How far the progress of generating is after UDK's sources were searched, and before the files are saved
const int SEARCHED_PERCENT = 30;
const int GENERATED_PERCENT = 60;

// Not next to the DLL, because the toolkit deletes that folder when it updates the plugin.
QSettings settings() {
    return QSettings("RLMM", PluginManifest::ID);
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

std::vector<std::filesystem::path> toPaths(const QStringList& files) {
    std::vector<std::filesystem::path> paths;
    for (const QString& file : files) {
        paths.push_back(QFileInfo(file).filesystemFilePath());
    }
    return paths;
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

QString sentence(QString text) {
    return text.isEmpty() ? text : text.replace(0, 1, text[0].toUpper());
}

}

DummyClassesWidget::DummyClassesWidget(QWidget* parent) :
    QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(createPackagesBox());
    layout->addWidget(createClassesBox());
    layout->addWidget(createUdkBox());
    layout->addStretch();

    connect(this, &DummyClassesWidget::progressed, this, [this](int percent) {
        if (mActiveTask) {
            mActiveTask->progress.setValue(percent);
        }
        });
    connect(&mDecryption, &CoreDecryption::progressed, this, &DummyClassesWidget::progressed);
    connect(&mDecryption, &CoreDecryption::finished, this, &DummyClassesWidget::onDecryptionFinished);
    connect(&mDecryption, &CoreDecryption::availabilityChanged, this, &DummyClassesWidget::updateState);
    connect(&mBuild, &UdkBuild::packageStarted, this, &DummyClassesWidget::onBuildPackageStarted);
    connect(&mBuild, &UdkBuild::finished, this, &DummyClassesWidget::finishTask);

    updateClassSet();
    refresh();
}

// Uninstalling a plugin deletes its widget while the toolkit keeps running, so stop everything
// that still uses the widget here.
DummyClassesWidget::~DummyClassesWidget() {
    if (mWorker) {
        mWorker->requestInterruption();
        mWorker->wait();
    }
}

void DummyClassesWidget::refresh() {
    if (isBusy()) {
        return;
    }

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
    mUdkEdit.setText(settings().value("udk").toString());
    mUdkButton.setText("Browse...");
    connect(&mUdkEdit, &QLineEdit::editingFinished, this, [this]() {
        settings().setValue("udk", mUdkEdit.text());
        refresh();
        });
    connect(&mUdkButton, &QPushButton::clicked, this, [this]() {
        const QString folder = QFileDialog::getExistingDirectory(this, "Select UDK Folder", mUdkEdit.text());
        if (!folder.isEmpty()) {
            mUdkEdit.setText(QDir::toNativeSeparators(folder));
            settings().setValue("udk", mUdkEdit.text());
            refresh();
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

    const UdkFolder udk(mUdkEdit.text());
    auto input = std::make_shared<dummygen::GeneratorInput>();
    input->game = mPackages.paths();
    input->udk = toPaths(udk.scripts());
    input->comments = toPaths(udk.dummyScripts());

    const QString output = mOutputEdit.text();
    const QString checklist = mChecklistEdit.text();
    const ClassSetInfo set = classSet();
    auto summary = std::make_shared<QString>();
    startTask(mGenerateTask, "Generating classes...", true);
    runInBackground([this, udk, input, output, checklist, set, summary]() -> QString {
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

    const QString output = mOutputEdit.text();
    auto udk = std::make_shared<UdkFolder>(mUdkEdit.text());
    startTask(mUdkTask, "Installing classes...", false);    // It would leave UDK with half of them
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

void DummyClassesWidget::onRebuildClicked() {
    const UdkFolder udk(mUdkEdit.text());
    mBuildCounts = udk.sourceCounts();
    mBuildTotal = qMax(1, std::accumulate(mBuildCounts.begin(), mBuildCounts.end(), 0));
    mBuildDone = 0;
    startTask(mUdkTask, "Rebuilding UDK...", true);
    mBuild.start(udk.compiler());
}

// UDK does not say how far it is, only which package it compiles next. The number of files tells about how
// long each of them takes.
void DummyClassesWidget::onBuildPackageStarted(const QString& name) {
    mUdkTask.status.setText("Rebuilding UDK: " + name);
    mUdkTask.progress.setValue(100 * mBuildDone / mBuildTotal);
    mBuildDone += mBuildCounts.take(name.toLower());
}

void DummyClassesWidget::onCancelClicked() {
    mActiveTask->cancelButton.setEnabled(false);
    if (mWorker && mWorker->isRunning()) {
        mWorker->requestInterruption();
    }
    else if (mActiveTask == &mDecryptTask) {
        mDecryption.cancel();
    }
    else {
        mBuild.cancel();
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

// For a part of the work in the background. It throws if the user has canceled, or if the
// plugin is unloaded.
Progress DummyClassesWidget::progressBetween(int start, int end, bool isCancelable) {
    return [this, start, end, isCancelable](int percent) {
        if (isCancelable && QThread::currentThread()->isInterruptionRequested()) {
            throw dummygen::Canceled();
        }
        emit progressed(start + (end - start) * percent / 100);
        };
}

// The work returns what went wrong, or an empty string. It must not touch widgets. What comes after it
// runs on the UI thread, but only if nothing went wrong, and returns the result to show.
void DummyClassesWidget::runInBackground(const std::function<QString()>& work, const std::function<QString()>& succeeded) {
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
            finishTask(true, succeeded());
        }
        else {
            const QString result = sentence(*error);
            qCWarning(pluginLog).noquote() << result;
            finishTask(false, result);
        }
        });
    mWorker->start();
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
