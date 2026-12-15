#include "document_session.h"

#include <filesystem>
#include <utility>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>

namespace tableur::ui {
namespace {

std::filesystem::path toPath(const QString& file) {
    return std::filesystem::path(file.toUtf8().toStdString());
}

}  // namespace

DocumentSession::DocumentSession(QObject* parent)
    : QObject(parent),
      recoveryFolder_(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/recovery") {}

bool DocumentSession::hasUnsavedChanges() const {
    return recovered_ || (workbook_ && workbook_->hasUnsavedChanges());
}

void DocumentSession::setRecoveryFolder(const QString& folder) {
    recoveryFolder_ = folder;
    recoveryFile_.clear();
}

Result<void> DocumentSession::writeRecoveryCopy() {
    if (!workbook_ || !hasUnsavedChanges()) return {};
    if (recoveryFile_.isEmpty()) {
        recoveryFile_ = QStringLiteral("recovery-%1-%2.ods")
                            .arg(QDateTime::currentMSecsSinceEpoch())
                            .arg(QUuid::createUuid().toString(QUuid::Id128));
    }
    if (!QDir().mkpath(recoveryFolder_)) {
        return EngineError{EngineError::Code::IoFailed, "cannot create the recovery folder"};
    }
    return workbook_->saveRecoveryCopy(toPath(recoveryFolder_ + "/" + recoveryFile_));
}

void DocumentSession::discardRecoveryCopy() {
    if (recoveryFile_.isEmpty()) return;
    QFile::remove(recoveryFolder_ + "/" + recoveryFile_);
    recoveryFile_.clear();
}

QStringList DocumentSession::recoveryFiles() const {
    QDir folder(recoveryFolder_);
    const QFileInfoList entries = folder.entryInfoList({QStringLiteral("recovery-*.ods")}, QDir::Files, QDir::Time);
    QStringList files;
    for (const QFileInfo& entry : entries) files.append(entry.absoluteFilePath());
    return files;
}

Result<void> DocumentSession::recover(const QString& file) {
    auto opened = Workbook::open(toPath(file));
    if (!opened) return opened.error();
    replaceWith(std::make_unique<Workbook>(std::move(opened).value()), QString());
    recoveryFile_ = QFileInfo(file).fileName();
    recovered_ = true;
    return {};
}

void DocumentSession::discardRecoveryFiles() {
    for (const QString& file : recoveryFiles()) QFile::remove(file);
    recoveryFile_.clear();
}

Result<void> DocumentSession::newWorkbook() {
    auto created = Workbook::create();
    if (!created) return created.error();
    replaceWith(std::make_unique<Workbook>(std::move(created).value()), QString());
    return {};
}

Result<void> DocumentSession::open(const QString& file) {
    auto opened = Workbook::open(toPath(file));
    if (!opened) return opened.error();
    replaceWith(std::make_unique<Workbook>(std::move(opened).value()), file);
    return {};
}

Result<void> DocumentSession::save() {
    if (path_.isEmpty() || !workbook_) {
        return EngineError{EngineError::Code::IoFailed, "the workbook has no file yet"};
    }
    if (auto saved = workbook_->save(toPath(path_)); !saved) return saved.error();
    recovered_ = false;
    discardRecoveryCopy();
    return {};
}

Result<void> DocumentSession::saveCopy(const QString& file) {
    if (!workbook_) return EngineError{EngineError::Code::IoFailed, "there is no workbook to save"};
    QString target = file;
    if (QFileInfo(target).suffix().isEmpty()) target += ".ods";
    // A copy is written like a recovery copy: the saved state of the document does not change.
    return workbook_->saveRecoveryCopy(toPath(target));
}

Result<void> DocumentSession::saveAs(const QString& file) {
    if (!workbook_) return EngineError{EngineError::Code::IoFailed, "there is no workbook to save"};
    QString target = file;
    if (QFileInfo(target).suffix().isEmpty()) target += ".ods";
    if (auto saved = workbook_->save(toPath(target)); !saved) return saved.error();
    path_ = target;
    recovered_ = false;
    discardRecoveryCopy();
    return {};
}

void DocumentSession::replaceWith(std::unique_ptr<Workbook> book, QString path) {
    emit aboutToReplace();
    // The workbook being replaced was saved or its changes were discarded, so its copy is no longer needed.
    discardRecoveryCopy();
    recovered_ = false;
    workbook_ = std::move(book);
    path_ = std::move(path);
    emit replaced();
}

}  // namespace tableur::ui
