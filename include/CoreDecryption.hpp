#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

// Decrypts the Core UPKs with RLUPKTool. That is another plugin, which the toolkit finds by its ID. Its methods and
// signals are only known by name, so this also works without it, and then has the reason.
class CoreDecryption : public QObject {
    Q_OBJECT
public:
    explicit CoreDecryption(QObject* parent = nullptr);
    ~CoreDecryption();    // Cancels

    // The folder in the tab, which is preferred to Rocket League's. Empty if it does not need to be decrypted.
    void setPreferredFolder(const QString& folder) { mPreferredFolder = folder; }

    // Why it cannot start, or an empty string
    QString problem() const;

    QString inputFolder() const;     // Has the game's packages, or is empty if they were not found
    QString outputFolder() const;    // The one selected in RLUPKTool

    // Returns why it could not start, or an empty string. In that case, finished() follows.
    QString start();
    void cancel();

signals:
    void availabilityChanged();    // RLUPKTool was installed or uninstalled
    void progressed(int percent);
    void finished(bool succeeded, const QString& result);

private slots:
    // Connected by name
    void onDecryptionProgress(int finishedCount, int count);
    void onDecryptionFinished(int decryptedCount, const QStringList& failures, bool isCanceled);

private:
    QString mPreferredFolder;
    QPointer<QObject> mTool;    // Null when nothing runs. RLUPKTool can be uninstalled at any time
};
