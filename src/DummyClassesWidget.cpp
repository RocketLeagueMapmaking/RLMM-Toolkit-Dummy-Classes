#include "DummyClassesWidget.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QSettings>
#include <QVBoxLayout>

#include <exception>
#include <initializer_list>
#include <memory>
#include <utility>

#include "GeneratedClasses.hpp"
#include "Generator.hpp"
#include "PluginManifest.hpp"

namespace {

// What is logged with this is in the toolkit's log (File > View Log)
Q_LOGGING_CATEGORY(pluginLog, PluginManifest::ID)

const int WORKER_STACK_SIZE = 16 * 1024 * 1024;    // The generator follows long chains of classes
const int MAX_LOGGED_FAILURES = 20;
const int PACKAGES_PER_ROW = 3;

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

// The icon and the text for a package
std::pair<QString, QString> describe(CorePackages::State state) {
    switch (state) {
    case CorePackages::State::Ready:
        return { "shape/check-tick", "ready" };
    case CorePackages::State::Encrypted:
        return { "action/lock", "still encrypted" };
    case CorePackages::State::Compressed:
        return { "misc/warning", "still compressed" };
    case CorePackages::State::Damaged:
        return { "misc/warning", "not readable" };
    case CorePackages::State::Missing:
        break;
    }
    return { "action/close", "missing" };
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
    layout->addWidget(createStatusBox());
    layout->addStretch();

    connect(this, &DummyClassesWidget::progressed, &mProgress, &QProgressBar::setValue);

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
    mPackagesEdit.setPlaceholderText("Folder with the decrypted and decompressed packages, such as the output folder of RLUPKTool");
    mPackagesEdit.setText(settings().value("packages").toString());
    mPackagesButton.setText("Browse...");
    connect(&mPackagesEdit, &QLineEdit::editingFinished, this, [this]() {
        settings().setValue("packages", mPackagesEdit.text());
        refresh();
        });
    connect(&mPackagesButton, &QPushButton::clicked, this, [this]() {
        const QString folder = QFileDialog::getExistingDirectory(this, "Folder with decrypted packages", mPackagesEdit.text());
        if (!folder.isEmpty()) {
            mPackagesEdit.setText(QDir::toNativeSeparators(folder));
            settings().setValue("packages", mPackagesEdit.text());
            refresh();
        }
        });

    auto* packages = new QGridLayout();
    for (int i = 0; i < int(dummygen::gamePackages().size()); ++i) {
        auto* icon = new IconLabel(describe(CorePackages::State::Missing).first);
        auto* label = new QLabel();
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
    layout->addLayout(packages);
    layout->addWidget(&mPackagesStatus);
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
        mPackageIcons[i]->setIcon(icon);
        mPackageLabels[i]->setText(package.name + ": " + text);
        mPackageLabels[i]->setToolTip(QDir::toNativeSeparators(QString::fromStdWString(package.path.wstring())));
    }
    mPackagesStatus.setText(mPackages.summary());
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

    mChecklistEdit.setPlaceholderText("Checklist, a .csv file with the columns Extraneous and Class");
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
        const QString path = QFileDialog::getOpenFileName(this, "Checklist", mChecklistEdit.text(), "Checklists (*.csv);;All files (*)");
        if (!path.isEmpty()) {
            mChecklistEdit.setText(QDir::toNativeSeparators(path));
            settings().setValue("checklist", mChecklistEdit.text());
            updateClassSet();
            updateState();
        }
        });
    connect(&mSaveChecklistButton, &QPushButton::clicked, this, &DummyClassesWidget::onSaveChecklistClicked);
    mChecklistRow.setLayout(createPathRow("file/file-text", "Checklist", { &mChecklistEdit, &mChecklistButton, &mSaveChecklistButton }));

    mOutputEdit.setPlaceholderText("Where to save the generated classes");
    mOutputEdit.setText(settings().value("output").toString());
    mOutputButton.setText("Browse...");
    connect(&mOutputEdit, &QLineEdit::textChanged, this, [this]() {
        settings().setValue("output", mOutputEdit.text());
        updateState();
        });
    connect(&mOutputEdit, &QLineEdit::editingFinished, this, &DummyClassesWidget::refresh);
    connect(&mOutputButton, &QPushButton::clicked, this, [this]() {
        const QString folder = QFileDialog::getExistingDirectory(this, "Folder for the generated classes", mOutputEdit.text());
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
    work->addWidget(&mGenerateHint, 1);

    mSetDescription.setWordWrap(true);
    auto* box = new QGroupBox("Classes");
    auto* layout = new QVBoxLayout(box);
    layout->addLayout(sets);
    layout->addWidget(&mSetDescription);
    layout->addWidget(&mChecklistRow);
    layout->addLayout(createPathRow("file/folder", "Folder", { &mOutputEdit, &mOutputButton }));
    layout->addLayout(work);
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
        mChecklistProblem = "Choose a checklist, or press New to make one";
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
            mChecklistProblem = "The checklist cannot be used: " + QString::fromUtf8(e.what());
        }
    }
    mSetDescription.setText(info.description + count);
}

void DummyClassesWidget::onSaveChecklistClicked() {
    const QString path = QFileDialog::getSaveFileName(this, "New checklist", "classes.csv", "Checklists (*.csv)");
    if (path.isEmpty()) {
        return;    // Canceled
    }
    const QByteArray list = recommendedChecklist();
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(list) != list.size() || !file.flush()) {
        QMessageBox::warning(this, "New checklist", file.errorString());
        return;
    }
    mChecklistEdit.setText(QDir::toNativeSeparators(path));
    settings().setValue("checklist", mChecklistEdit.text());
    updateClassSet();
    updateState();
}

// ---------- UDK ----------

QGroupBox* DummyClassesWidget::createUdkBox() {
    mUdkEdit.setPlaceholderText("UDK's folder, which has UDKGame in it, such as C:\\UDK\\Custom");
    mUdkEdit.setText(settings().value("udk").toString());
    mUdkButton.setText("Browse...");
    connect(&mUdkEdit, &QLineEdit::editingFinished, this, [this]() {
        settings().setValue("udk", mUdkEdit.text());
        refresh();
        });
    connect(&mUdkButton, &QPushButton::clicked, this, [this]() {
        const QString folder = QFileDialog::getExistingDirectory(this, "Folder of UDK", mUdkEdit.text());
        if (!folder.isEmpty()) {
            mUdkEdit.setText(QDir::toNativeSeparators(folder));
            settings().setValue("udk", mUdkEdit.text());
            refresh();
        }
        });

    mInstallButton.setText("Install");
    mInstallButton.setIcon(toolkitIcon("action/download"));
    mInstallButton.setToolTip("Replaces UDK's dummy classes with the generated ones, and adds their packages to DefaultEngine.ini");
    connect(&mInstallButton, &QPushButton::clicked, this, &DummyClassesWidget::onInstallClicked);
    mRebuildButton.setText("Rebuild UDK");
    mRebuildButton.setIcon(toolkitIcon("action/build"));
    mRebuildButton.setToolTip("Compiles all of UDK's scripts. Close UDK first");
    connect(&mRebuildButton, &QPushButton::clicked, this, &DummyClassesWidget::onRebuildClicked);
    auto* work = new QHBoxLayout();
    work->addWidget(&mInstallButton);
    work->addWidget(&mRebuildButton);
    work->addWidget(&mInstallHint, 1);

    auto* box = new QGroupBox("UDK");
    auto* layout = new QVBoxLayout(box);
    layout->addLayout(createPathRow("file/folder", "Folder", { &mUdkEdit, &mUdkButton }));
    layout->addWidget(&mUdkStatus);
    layout->addLayout(work);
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
        details.append(QString("Files that were changed since then: %L1").arg(mInstalled.changedCount));
    }
    const ClassRecord generated = ClassRecord::load(mOutputEdit.text());
    if (mInstalled.source == InstalledClasses::Source::Plugin && generated.isValid()) {
        const ClassRecord::Difference difference = generated.differenceTo(mInstalled.record);
        details.append(difference.isEmpty() ? "Same as in the output folder"
            : QString("The output folder has %L1 new, %L2 changed and %L3 removed files")
                .arg(difference.added).arg(difference.changed).arg(difference.removed));
    }
    if (!mInstalled.isInIni) {
        details.append("Their packages are not in DefaultEngine.ini");
    }
    if (!mInstalled.isCompiled) {
        details.append("UDK was not rebuilt yet");
    }
    mUdkStatus.setText("Installed: " + mInstalled.description + (details.isEmpty() ? "" : "\n" + details.join(". ")));
}

// ---------- work ----------

QGroupBox* DummyClassesWidget::createStatusBox() {
    mCancelButton.setText("Cancel");
    connect(&mCancelButton, &QPushButton::clicked, this, &DummyClassesWidget::onCancelClicked);
    connect(&mBuild, &UdkBuild::packageStarted, this, [this](const QString& name) {
        mActivity = "Rebuilding UDK: " + name;
        updateState();
        });
    connect(&mBuild, &UdkBuild::finished, this, [this](bool succeeded, const QString& result) {
        mActivity.clear();
        mSummary = result;
        mProgress.setRange(0, 100);
        mProgress.setValue(succeeded ? 100 : 0);
        refresh();
        });

    auto* work = new QHBoxLayout();
    work->addWidget(&mProgress, 1);
    work->addWidget(&mCancelButton);

    mStatus.setWordWrap(true);
    auto* box = new QGroupBox("Status");
    auto* layout = new QVBoxLayout(box);
    layout->addLayout(work);
    layout->addWidget(&mStatus);
    return box;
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
    input->generatedBefore = udk.generatedClasses();

    const QString output = mOutputEdit.text();
    const QString checklist = mChecklistEdit.text();
    const ClassSetInfo set = classSet();
    auto summary = std::make_shared<QString>();
    runInBackground("Generating...", [this, input, output, checklist, set, summary]() -> QString {
        input->filter = loadClassFilter(set.set, checklist);
        const dummygen::GeneratorResult result = dummygen::generate(*input, [this](int percent) {
            emit progressed(percent);
            return !QThread::currentThread()->isInterruptionRequested();
            });
        const QString error = GeneratedClasses::save(result, set.name, output);
        if (!error.isEmpty()) {
            return error;
        }
        for (std::size_t i = 0; i < result.failures.size() && i < MAX_LOGGED_FAILURES; ++i) {
            qCWarning(pluginLog).noquote() << "Not read:" << QString::fromStdString(result.failures[i]);
        }
        *summary = QString("Generated %L1 classes (%2). What was left out is in %3").arg(result.classCount).arg(set.name)
            .arg(QDir::toNativeSeparators(QDir(output).filePath(GeneratedClasses::REPORT_FILE)));
        qCInfo(pluginLog).noquote() << *summary;
        if (input->comments.empty()) {
            *summary += ". They have no comments and icons, because UDK has no older dummy classes to take them from";
        }
        if (!result.failures.empty()) {
            *summary += ". Not everything could be read, see File > View Log";
        }
        return {};
        }, [this, summary]() {
            mSummary = *summary;
            });
}

void DummyClassesWidget::onInstallClicked() {
    refresh();
    if (!mInstallButton.isEnabled()) {
        return;
    }
    if (mInstalled.isWorthKeeping()) {
        QMessageBox question(QMessageBox::Question, "Install", "Replace the classes that UDK has?", QMessageBox::Cancel, this);
        question.setInformativeText(mInstalled.description + (mInstalled.changedCount > 0 ? ".\n\nThe files that you have changed" : ".\n\nThey")
            + " are kept in Development\\DummyClassesBackup. Close UDK first.");
        const QPushButton* install = question.addButton("Install", QMessageBox::AcceptRole);
        question.exec();
        if (question.clickedButton() != install) {
            return;
        }
    }

    const QString output = mOutputEdit.text();
    auto udk = std::make_shared<UdkFolder>(mUdkEdit.text());
    mProgress.setRange(0, 0);    // It does not take long enough to count
    runInBackground("Installing...", [udk, output]() {
        const QString error = udk->install(output);
        const QString backup = udk->backupPath().isEmpty() ? "" : ". What was there before is in " + QDir::toNativeSeparators(udk->backupPath());
        return error.isEmpty() ? QString() : error + backup;
        }, [this, udk]() {
            updateInstalled();
            mSummary = "Installed " + mInstalled.description;
            if (!udk->backupPath().isEmpty()) {
                mSummary += ". What was there before is in " + QDir::toNativeSeparators(udk->backupPath());
            }
            qCInfo(pluginLog).noquote() << mSummary;
            });
}

void DummyClassesWidget::onRebuildClicked() {
    mActivity = "Rebuilding UDK...";
    mSummary.clear();
    mProgress.setRange(0, 0);    // UDK does not say how far it is
    updateState();
    mBuild.start(UdkFolder(mUdkEdit.text()).compiler());
}

void DummyClassesWidget::onCancelClicked() {
    mCancelButton.setEnabled(false);
    if (mWorker && mWorker->isRunning()) {
        mWorker->requestInterruption();
    }
    else {
        mBuild.cancel();
    }
}

// The work returns what went wrong, or an empty string. It must not touch widgets. What comes after it
// runs on the UI thread, but only if nothing went wrong.
void DummyClassesWidget::runInBackground(const QString& activity, const std::function<QString()>& work, const std::function<void()>& succeeded) {
    mActivity = activity;
    mSummary.clear();
    mProgress.setValue(0);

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
        mActivity.clear();
        mProgress.setRange(0, 100);
        if (error->isEmpty()) {
            mProgress.setValue(100);
            succeeded();
        }
        else {
            mSummary = sentence(*error);
            mProgress.setValue(0);
            qCWarning(pluginLog).noquote() << mSummary;
        }
        refresh();
        });
    mWorker->start();
    updateState();
}

// ---------- state ----------

bool DummyClassesWidget::isBusy() const {
    return !mActivity.isEmpty();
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
    mCancelButton.setEnabled(busy);
    mStatus.setText(busy ? mActivity : mSummary);
    if (busy) {
        mGenerateButton.setEnabled(false);
        mInstallButton.setEnabled(false);
        mRebuildButton.setEnabled(false);
        return;
    }

    QString missing;
    if (!mPackages.isReady()) {
        missing = "The Core UPKs are not ready yet";
    }
    else if (!mUdkProblem.isEmpty()) {
        missing = "Choose the folder of your UDK first. Its scripts tell which classes are missing";
    }
    else if (!mChecklistProblem.isEmpty()) {
        missing = mChecklistProblem;
    }
    else if (mOutputEdit.text().isEmpty()) {
        missing = "Choose an output folder";
    }
    mGenerateButton.setEnabled(missing.isEmpty());
    mGenerateHint.setText(missing);

    const bool hasGenerated = ClassRecord::load(mOutputEdit.text()).isValid();
    mInstallButton.setEnabled(hasGenerated && mUdkProblem.isEmpty());
    mInstallHint.setText(hasGenerated ? "" : "Generate classes first");
    mRebuildButton.setEnabled(mUdkProblem.isEmpty() && !UdkFolder(mUdkEdit.text()).compiler().isEmpty());
}
