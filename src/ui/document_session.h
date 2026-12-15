#pragma once

#include <memory>

#include <QObject>
#include <QString>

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

    // True when there are edits that are not saved yet.
    bool hasUnsavedChanges() const;

    // Replaces the current workbook with a new one. Listeners are told before the old workbook is
    // destroyed, so they can detach from it (aboutToReplace) and attach to the new one (replaced).
    Result<void> newWorkbook();
    Result<void> open(const QString& file);

    // Saves to the current path. Fails with IoFailed if the workbook has never been saved.
    Result<void> save();
    // Saves to a new path. Adds ".ods" when the path has no extension.
    Result<void> saveAs(const QString& file);

signals:
    void aboutToReplace();
    void replaced();

private:
    void replaceWith(std::unique_ptr<Workbook> book, QString path);

    std::unique_ptr<Workbook> workbook_;
    QString path_;
};

}  // namespace tableur::ui
