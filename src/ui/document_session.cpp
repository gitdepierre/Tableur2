#include "document_session.h"

#include <filesystem>
#include <utility>

#include <QFileInfo>

namespace tableur::ui {
namespace {

std::filesystem::path toPath(const QString& file) {
    return std::filesystem::path(file.toUtf8().toStdString());
}

}  // namespace

DocumentSession::DocumentSession(QObject* parent) : QObject(parent) {}

bool DocumentSession::hasUnsavedChanges() const {
    return workbook_ && workbook_->hasUnsavedChanges();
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
    return workbook_->save(toPath(path_));
}

Result<void> DocumentSession::saveAs(const QString& file) {
    if (!workbook_) return EngineError{EngineError::Code::IoFailed, "there is no workbook to save"};
    QString target = file;
    if (QFileInfo(target).suffix().isEmpty()) target += ".ods";
    if (auto saved = workbook_->save(toPath(target)); !saved) return saved.error();
    path_ = target;
    return {};
}

void DocumentSession::replaceWith(std::unique_ptr<Workbook> book, QString path) {
    emit aboutToReplace();
    workbook_ = std::move(book);
    path_ = std::move(path);
    emit replaced();
}

}  // namespace tableur::ui
