#pragma once

#include <QDialog>

#include "tableur/engine/workbook.h"

class QComboBox;

namespace tableur::ui {

// Asks for the separator, decimal mark and encoding of a CSV or TSV file (FR-F04, FR-F05).
class CsvOptionsDialog : public QDialog {
    Q_OBJECT

public:
    // `importing` chooses the labels; `tabSeparated` preselects Tab for .tsv files.
    CsvOptionsDialog(bool importing, bool tabSeparated, QWidget* parent = nullptr);

    CsvOptions options() const;

private:
    QComboBox* separator_;
    QComboBox* decimalMark_;
    QComboBox* encoding_;
};

}  // namespace tableur::ui
