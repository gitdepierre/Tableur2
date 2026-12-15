#pragma once

#include <memory>

#include <QObject>
#include <QString>
#include <QStringList>

#include "tableur/engine/result.h"
#include "tableur/engine/workbook.h"

namespace tableur::ui {

// The workbook the window shows, and the file it belongs to. It holds the rules for new, open, save and
// save as, and it reports errors from the engine unchanged. Qt strings are converted to UTF-8 here.
class DocumentSession : public QObject {
    Q_OBJECT

public:
    explicit DocumentSession(QObject* parent = nullptr);

    // The workbook, or null before the first New or Open.
    Workbook* workbook() const { return workbook_.get(); }

    // The file the workbook was opened from or saved to. Empty for a new workbook.
    QString path() const { return path_; }

    // True when there are edits that are not saved yet, including a recovered workbook that was never saved.
    bool hasUnsavedChanges() const;

    // Replaces the current workbook with a new one. Listeners are told before the old workbook is
    // destroyed, so they can detach from it (aboutToReplace) and attach to the new one (replaced).
    Result<void> newWorkbook();
    Result<void> open(const QString& file);

    // Saves to the current path. Fails with IoFailed if the workbook has never been saved.
    Result<void> save();
    // Saves to a new path. Adds ".ods" when the path has no extension.
    Result<void> saveAs(const QString& file);
    // Writes a copy without changing the workbook's file or its unsaved state (File > Save a Copy).
    Result<void> saveCopy(const QString& file);

    // Recovery copies (FR-F11). Unsaved work is written to the recovery folder; a save removes its copy.
    // The folder defaults to the application's data folder and can be changed (tests use a temporary one).
    QString recoveryFolder() const { return recoveryFolder_; }
    void setRecoveryFolder(const QString& folder);
    // Backup copies (FR-F10): before a save overwrites a file, the old file is kept in the backup folder. The
    // newest copies are kept; older ones are removed.
    void setBackupFolder(const QString& folder);
    QString backupFolder() const { return backupFolder_; }
    // How many backup copies are kept per document (FR-F10). Between 1 and 50.
    void setBackupsKept(int count);
    int backupsKept() const { return backupsKept_; }
    Result<void> writeRecoveryCopy();
    void discardRecoveryCopy();
    // Recovery copies that were left behind, newest first.
    QStringList recoveryFiles() const;
    // Opens a recovery copy as a workbook that has no file yet and is unsaved. The copy is kept until the
    // workbook is saved, so a second crash does not lose it.
    Result<void> recover(const QString& file);
    void discardRecoveryFiles();

signals:
    void aboutToReplace();
    void replaced();

private:
    void replaceWith(std::unique_ptr<Workbook> book, QString path);

    std::unique_ptr<Workbook> workbook_;
    QString path_;
    QString recoveryFolder_;
    int backupsKept_ = 5;
    QString backupFolder_;
    Result<void> backUpBeforeOverwrite(const QString& target);
    QString recoveryFile_;     // this workbook's copy, a file name inside recoveryFolder_; empty until written
    bool recovered_ = false;   // the workbook was recovered and has not been saved
};

}  // namespace tableur::ui
