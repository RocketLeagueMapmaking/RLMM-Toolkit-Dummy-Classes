#include "CoreDecryption.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QVariant>

#include "Generator.hpp"

namespace {

const char* const RLUPKTOOL_ID = "RLUPKTool";

// The toolkit's plugin manager, or null in versions that cannot find other plugins
QObject* pluginManager() {
    return QCoreApplication::instance()->property("rlmmPlugins").value<QObject*>();
}

QObject* findRlupkTool() {
    QObject* tool = nullptr;
    if (QObject* plugins = pluginManager()) {
        QMetaObject::invokeMethod(plugins, "findPlugin", Q_RETURN_ARG(QObject*, tool), Q_ARG(QString, RLUPKTOOL_ID));
    }
    return tool;
}

QString rlupkToolFolder(const QString& setting) {
    return QSettings("RLMM", RLUPKTOOL_ID).value(setting).toString();
}

// The packages as the game has them, without those that are already decrypted
QStringList corePackagesIn(const QString& folder) {
    QStringList packages;
    for (const std::string& name : dummygen::gamePackages()) {
        packages.append(QDir(folder).filePath(QString::fromStdString(name) + ".upk"));
    }
    return packages;
}

bool hasCorePackages(const QString& folder) {
    if (folder.isEmpty()) {    // That would be the current folder
        return false;
    }
    for (const QString& package : corePackagesIn(folder)) {
        if (!QFileInfo::exists(package)) {
            return false;
        }
    }
    return true;
}

}

CoreDecryption::CoreDecryption(QObject* parent) :
    QObject(parent)
{
    if (QObject* plugins = pluginManager()) {
        connect(plugins, SIGNAL(pluginLoaded(QString)), this, SIGNAL(availabilityChanged()));
        connect(plugins, SIGNAL(pluginUnloading(QString)), this, SIGNAL(availabilityChanged()));
    }
}

CoreDecryption::~CoreDecryption() {
    cancel();
}

QString CoreDecryption::problem() const {
    if (!pluginManager()) {
        return "Requires a newer version of RLMM Toolkit";
    }
    const QObject* tool = findRlupkTool();
    if (!tool) {
        return "Requires RLUPKTool Plugin";
    }
    if (tool->metaObject()->indexOfMethod("decrypt(QStringList,QString)") < 0) {
        return "Requires a newer version of RLUPKTool Plugin";
    }
    if (inputFolder().isEmpty()) {
        return "Requires Rocket League's CookedPCConsole folder. Select it above or in RLUPKTool";
    }
    if (outputFolder().isEmpty()) {
        return "Requires an output folder. Select it in RLUPKTool";
    }
    return {};
}

QString CoreDecryption::inputFolder() const {
    const QString game = QSettings("RLMM", "RLMMToolkit").value("rocketLeaguePath").toString();
    for (const QString& folder : { mPreferredFolder, game.isEmpty() ? QString() : QDir(game).filePath("TAGame/CookedPCConsole"),
        rlupkToolFolder("folder") }) {
        if (hasCorePackages(folder)) {
            return folder;
        }
    }
    return {};
}

QString CoreDecryption::outputFolder() const {
    return rlupkToolFolder("output");
}

QString CoreDecryption::start() {
    QString error = problem();
    if (!error.isEmpty()) {
        return error;
    }

    mTool = findRlupkTool();
    connect(mTool, SIGNAL(decryptionProgress(int, int)), this, SLOT(onDecryptionProgress(int, int)));
    connect(mTool, SIGNAL(decryptionFinished(int, QStringList, bool)), this, SLOT(onDecryptionFinished(int, QStringList, bool)));
    const bool isCalled = QMetaObject::invokeMethod(mTool, "decrypt", Q_RETURN_ARG(QString, error),
        Q_ARG(QStringList, corePackagesIn(inputFolder())), Q_ARG(QString, outputFolder()));
    if (!isCalled) {
        error = "RLUPKTool could not be called";
    }
    if (!error.isEmpty()) {
        mTool->disconnect(this);
        mTool = nullptr;
    }
    return error;
}

void CoreDecryption::cancel() {
    if (mTool) {
        QMetaObject::invokeMethod(mTool, "cancelDecryption");
    }
}

void CoreDecryption::onDecryptionProgress(int finishedCount, int count) {
    emit progressed(100 * finishedCount / qMax(1, count));
}

void CoreDecryption::onDecryptionFinished(int decryptedCount, const QStringList& failures, bool isCanceled) {
    mTool->disconnect(this);
    mTool = nullptr;
    if (!failures.isEmpty()) {
        emit finished(false, "Decryption failed: " + failures.join(", "));
    }
    else if (isCanceled) {
        emit finished(false, "Canceled");
    }
    else {
        emit finished(true, QString("Decrypted %1 Core UPKs").arg(decryptedCount));
    }
}
