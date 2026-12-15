#include "csv_options_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>

namespace tableur::ui {

CsvOptionsDialog::CsvOptionsDialog(bool importing, bool tabSeparated, QWidget* parent)
    : QDialog(parent),
      separator_(new QComboBox(this)),
      decimalMark_(new QComboBox(this)),
      encoding_(new QComboBox(this)) {
    setWindowTitle(importing ? tr("Import Text") : tr("Export Text"));

    separator_->addItem(tr("Comma"), QChar(','));
    separator_->addItem(tr("Semicolon"), QChar(';'));
    separator_->addItem(tr("Tab"), QChar('\t'));
    separator_->setCurrentIndex(tabSeparated ? 2 : 0);

    decimalMark_->addItem(tr("Point (1.5)"), QChar('.'));
    decimalMark_->addItem(tr("Comma (1,5)"), QChar(','));

    encoding_->addItem(tr("Automatic"), static_cast<int>(TextEncoding::Automatic));
    encoding_->addItem(tr("UTF-8"), static_cast<int>(TextEncoding::Utf8));
    encoding_->addItem(tr("Windows-1252"), static_cast<int>(TextEncoding::Windows1252));

    auto* form = new QFormLayout;
    form->addRow(tr("Separator:"), separator_);
    form->addRow(tr("Decimal mark:"), decimalMark_);
    form->addRow(tr("Encoding:"), encoding_);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

CsvOptions CsvOptionsDialog::options() const {
    CsvOptions options;
    options.separator = static_cast<char>(separator_->currentData().toChar().toLatin1());
    options.decimalMark = static_cast<char>(decimalMark_->currentData().toChar().toLatin1());
    options.encoding = static_cast<TextEncoding>(encoding_->currentData().toInt());
    return options;
}

}  // namespace tableur::ui
