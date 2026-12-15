#include "main_window.h"

#include <QAction>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTabBar>
#include <QVBoxLayout>
#include <QVariant>

#include "document_session.h"
#include "grid/grid_view.h"

namespace tableur::ui {
namespace {

constexpr auto kOdsFilter = "OpenDocument spreadsheet (*.ods)";

// Plain sentences for the engine's error codes. The engine's own text is kept for unknown codes.
QString describe(const EngineError& error) {
    switch (error.code) {
        case EngineError::Code::IoFailed:
            return QObject::tr("The file could not be read or written.");
        case EngineError::Code::CorruptFile:
            return QObject::tr("The file is damaged and cannot be opened.");
        case EngineError::Code::UnsupportedVersion:
            return QObject::tr("The file was made by a newer version of this application.");
        case EngineError::Code::NameInUse:
            return QObject::tr("A sheet with this name already exists.");
        case EngineError::Code::InvalidName:
            return QObject::tr("The sheet name contains characters that are not allowed.");
        default:
            return QString::fromStdString(error.message);
    }
}

}  // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent),
      session_(new DocumentSession(this)),
      grid_(new GridView),
      tabs_(new QTabBar),
      status_(new QLabel),
      undoAction_(nullptr),
      redoAction_(nullptr),
      currentSheet_{} {
    setWindowTitle(tr("Tableur"));
    resize(1000, 640);

    // Adds a menu command with a standard shortcut. The shortcut is the platform's own.
    const auto addCommand = [this](QMenu* menu, const QString& text, QKeySequence::StandardKey key,
                                   auto slot) {
        QAction* action = menu->addAction(text);
        action->setShortcut(key);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    QMenu* file = menuBar()->addMenu(tr("&File"));
    addCommand(file, tr("&New"), QKeySequence::New, [this] { newDocument(); });
    addCommand(file, tr("&Open..."), QKeySequence::Open, [this] { openDocument(); });
    file->addSeparator();
    addCommand(file, tr("&Save"), QKeySequence::Save, [this] { saveDocument(); });
    addCommand(file, tr("Save &As..."), QKeySequence::SaveAs, [this] { saveDocumentAs(); });
    file->addSeparator();
    addCommand(file, tr("&Quit"), QKeySequence::Quit, [this] { close(); });

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    undoAction_ = addCommand(edit, tr("&Undo"), QKeySequence::Undo, [this] { undo(); });
    redoAction_ = addCommand(edit, tr("&Redo"), QKeySequence::Redo, [this] { redo(); });

    // Sheet tabs above the grid; the cell line is in the status bar.
    tabs_->setObjectName("sheetTabs");
    tabs_->setExpanding(false);
    grid_->setObjectName("grid");
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(tabs_);
    layout->addWidget(grid_, 1);
    setCentralWidget(central);
    status_->setObjectName("cellStatus");
    statusBar()->addPermanentWidget(status_);

    connect(tabs_, &QTabBar::currentChanged, this, [this](int index) {
        if (index >= 0) showSheet(SheetId{tabs_->tabData(index).toUInt()});
    });

    // The session tells the grid when the workbook is about to be replaced, so the grid can detach from it.
    connect(session_, &DocumentSession::aboutToReplace, this, [this] { grid_->detach(); });
    connect(session_, &DocumentSession::replaced, this, &MainWindow::refreshSheets);
    connect(grid_, &GridView::currentCellChanged, this, [this](CellAddress) { updateStatus(); });
    connect(grid_, &GridView::workbookChanged, this, [this] {
        updateCommands();
        updateStatus();
        setWindowModified(session_->hasUnsavedChanges());
    });

    if (auto created = session_->newWorkbook(); !created) showError(tr("Create workbook"), created.error());
    grid_->setFocus();
}

MainWindow::~MainWindow() {
    grid_->detach();
}

void MainWindow::newDocument() {
    if (!confirmDiscardChanges()) return;
    if (auto created = session_->newWorkbook(); !created) showError(tr("Create workbook"), created.error());
}

void MainWindow::openDocument() {
    if (!confirmDiscardChanges()) return;
    const QString file = QFileDialog::getOpenFileName(this, tr("Open"), QString(), tr(kOdsFilter));
    if (file.isEmpty()) return;
    if (auto opened = session_->open(file); !opened) showError(tr("Open %1").arg(file), opened.error());
}

bool MainWindow::saveDocument() {
    if (session_->path().isEmpty()) return saveDocumentAs();
    if (auto saved = session_->save(); !saved) {
        showError(tr("Save"), saved.error());
        return false;
    }
    setWindowModified(session_->hasUnsavedChanges());
    return true;
}

bool MainWindow::saveDocumentAs() {
    const QString file = QFileDialog::getSaveFileName(this, tr("Save As"), session_->path(), tr(kOdsFilter));
    if (file.isEmpty()) return false;
    if (auto saved = session_->saveAs(file); !saved) {
        showError(tr("Save %1").arg(file), saved.error());
        return false;
    }
    setWindowModified(session_->hasUnsavedChanges());
    return true;
}

void MainWindow::undo() {
    if (!session_->workbook()) return;
    if (auto done = session_->workbook()->undo(); !done) showError(tr("Undo"), done.error());
    refreshSheets();
}

void MainWindow::redo() {
    if (!session_->workbook()) return;
    if (auto done = session_->workbook()->redo(); !done) showError(tr("Redo"), done.error());
    refreshSheets();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (confirmDiscardChanges()) {
        event->accept();
    } else {
        event->ignore();
    }
}

bool MainWindow::confirmDiscardChanges() {
    if (!session_->hasUnsavedChanges()) return true;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setText(tr("Save the changes to this workbook?"));
    box.setInformativeText(tr("Your changes will be lost if you do not save them."));
    QPushButton* save = box.addButton(tr("Save"), QMessageBox::AcceptRole);
    QPushButton* discard = box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(save);
    box.exec();
    if (box.clickedButton() == save) return saveDocument();
    return box.clickedButton() == discard;
}

void MainWindow::showSheet(SheetId sheet) {
    currentSheet_ = sheet;
    if (session_->workbook()) grid_->attach(session_->workbook(), sheet);
    updateStatus();
}

// Rebuilds the sheet tabs from the workbook and keeps the current sheet selected when it still exists.
void MainWindow::refreshSheets() {
    Workbook* book = session_->workbook();
    tabs_->blockSignals(true);
    while (tabs_->count() > 0) tabs_->removeTab(0);
    int selected = -1;
    SheetId target = currentSheet_;
    if (book) {
        const auto sheets = book->sheets();
        for (const SheetInfo& info : sheets) {
            const int index = tabs_->addTab(QString::fromStdString(info.name));
            tabs_->setTabData(index, QVariant::fromValue(info.id.value));
            if (selected < 0 || info.id == target) selected = index;
        }
        if (selected >= 0) target = SheetId{tabs_->tabData(selected).toUInt()};
    }
    tabs_->setCurrentIndex(selected);
    tabs_->blockSignals(false);
    if (selected >= 0) {
        showSheet(target);
    } else {
        grid_->detach();
    }
    updateCommands();
    setWindowModified(session_->hasUnsavedChanges());
    setWindowTitle(QStringLiteral("%1[*] - %2").arg(
        session_->path().isEmpty() ? tr("Untitled") : QFileInfo(session_->path()).completeBaseName(), tr("Tableur")));
}

void MainWindow::updateCommands() {
    Workbook* book = session_->workbook();
    undoAction_->setEnabled(book && book->canUndo());
    redoAction_->setEnabled(book && book->canRedo());
}

void MainWindow::updateStatus() {
    const CellAddress at = grid_->currentCell();
    QString text = QString::fromStdString(toA1(at));
    if (session_->workbook()) {
        if (const auto cell = session_->workbook()->cell(currentSheet_, at); cell && !cell.value().formula.empty()) {
            text += QStringLiteral("   ") + QString::fromStdString(cell.value().formula);
        }
    }
    status_->setText(text);
}

void MainWindow::showError(const QString& action, const EngineError& error) {
    QMessageBox::warning(this, tr("Tableur"), tr("%1 failed.\n\n%2").arg(action, describe(error)));
}

}  // namespace tableur::ui
