#include "main_window.h"

#include <QAction>
#include <QColor>
#include <QColorDialog>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QDialog>
#include <QPageSetupDialog>
#include <QPrintDialog>
#include <QPainter>
#include <QPixmap>
#include <QPrinter>
#include <QTextDocument>
#include <memory>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QCloseEvent>
#include <QEvent>
#include <QComboBox>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QSettings>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QStringList>
#include <QInputDialog>
#include <QMouseEvent>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QApplication>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <cstdint>
#include <filesystem>

#include "csv_options_dialog.h"
#include "document_session.h"
#include "grid/grid_view.h"

namespace tableur::ui {
namespace {

constexpr auto kOdsFilter = "OpenDocument spreadsheet (*.ods)";
constexpr int kRecentFileLimit = 10;

// Every open document window, in the order they were opened. The Window menu lists them.
QList<MainWindow*>& openWindows() {
    static QList<MainWindow*> windows;
    return windows;
}

// Most recent first. Stored in the user's settings, so the list survives a restart.
QStringList recentFileList() {
    return QSettings().value(QStringLiteral("recentFiles")).toStringList();
}

void rememberRecentFile(const QString& file) {
    QSettings settings;
    QStringList files = recentFileList();
    files.removeAll(file);
    files.prepend(file);
    while (files.size() > kRecentFileLimit) files.removeLast();
    settings.setValue(QStringLiteral("recentFiles"), files);
}

// The name shown for a document in menus and the window title.
QString documentName(const QString& path) {
    return path.isEmpty() ? QObject::tr("Untitled") : QFileInfo(path).completeBaseName();
}

// Plain sentences for the engine's error codes. The engine's own text is kept for unknown codes.
QString describe(const EngineError& error) {
    switch (error.code) {
        case EngineError::Code::IoFailed:
            return QObject::tr("The file could not be read or written.");
        case EngineError::Code::CorruptFile:
            return QObject::tr("The file is damaged and cannot be opened.");
        case EngineError::Code::UnsupportedVersion:
            return QObject::tr("The file was made by a newer version of this application.");
        case EngineError::Code::ReadOnly:
            return QObject::tr("This file is read-only. It was made by a newer version of this application.");
        case EngineError::Code::NameInUse:
            return QObject::tr("A sheet with this name already exists.");
        case EngineError::Code::InvalidName:
            return QObject::tr("The sheet name contains characters that are not allowed.");
        case EngineError::Code::InvalidFormula:
            return QObject::tr("The formula is not valid.");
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
      formulaBar_(new QLineEdit),
      nameBox_(new QLabel),
      status_(new QLabel),
      undoAction_(nullptr),
      redoAction_(nullptr),
      currentSheet_{},
      autosave_(new QTimer(this)) {
    setWindowTitle(tr("Tableur"));
    resize(1000, 640);
    openWindows().append(this);

    // Adds a menu command. Its tooltip names the shortcut, and the same action is used by the toolbar.
    const auto addCommand = [this](QMenu* menu, const QString& text, const QKeySequence& key, auto slot) {
        QAction* action = menu->addAction(text);
        action->setShortcut(key);
        QString tip = QString(text).remove(QLatin1Char('&')).remove(QStringLiteral("..."));
        if (!key.isEmpty()) tip += QStringLiteral(" (%1)").arg(key.toString(QKeySequence::NativeText));
        action->setToolTip(tip);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    QMenu* file = menuBar()->addMenu(tr("&File"));
    QAction* newAction = addCommand(file, tr("&New"), QKeySequence::New, [this] { newDocument(); });
    QAction* openAction = addCommand(file, tr("&Open..."), QKeySequence::Open, [this] { openDocument(); });
    file->addSeparator();
    addCommand(file, tr("&Import Text (CSV, TSV)..."), QKeySequence(), [this] { importCsv(); });
    addCommand(file, tr("&Export Text (CSV, TSV)..."), QKeySequence(), [this] { exportCsv(); });
    addCommand(file, tr("Export &Markdown..."), QKeySequence(), [this] {
        exportTextFile(tr("Export Markdown"), tr("Markdown (*.md)"), ".md", Workbook::ExportFormat::Markdown);
    });
    addCommand(file, tr("Export &HTML..."), QKeySequence(), [this] {
        exportTextFile(tr("Export HTML"), tr("HTML (*.html *.htm)"), ".html", Workbook::ExportFormat::Html);
    });
    addCommand(file, tr("Export &PDF..."), QKeySequence(), [this] { exportPdf(); });
    addCommand(file, tr("Export &Flat ODS..."), QKeySequence(), [this] {
        if (!session_->workbook()) return;
        if (grid_->isEditing() && !grid_->commitEdit()) return;
        QString target = QFileDialog::getSaveFileName(this, tr("Export Flat ODS"), QString(), tr("Flat ODS (*.fods)"));
        if (target.isEmpty()) return;
        if (!target.endsWith(".fods", Qt::CaseInsensitive)) target += ".fods";
        if (auto written = session_->workbook()->exportFlatOds(std::filesystem::path(target.toUtf8().toStdString())); !written) {
            reportError(tr("Export %1").arg(target), written.error());
        }
    });
    file->addSeparator();
    addCommand(file, tr("Page Set&up..."), QKeySequence(), [this] { pageSetup(); });
    addCommand(file, tr("Document &Properties..."), QKeySequence(), [this] { documentProperties(); });
    file->addSeparator();
    addCommand(file, tr("&Preferences..."), QKeySequence(QKeySequence::Preferences), [this] { preferences(); });
    addCommand(file, tr("&Print..."), QKeySequence::Print, [this] { printSheet(); });
    file->addSeparator();
    QAction* saveAction = addCommand(file, tr("&Save"), QKeySequence::Save, [this] { saveDocument(); });
    addCommand(file, tr("Save &As..."), QKeySequence::SaveAs, [this] { saveDocumentAs(); });
    addCommand(file, tr("Save a &Copy..."), QKeySequence(), [this] { saveCopyAs(); });
    file->addSeparator();
    QMenu* recent = file->addMenu(tr("Open &Recent"));
    connect(recent, &QMenu::aboutToShow, this, [this, recent] { populateRecentMenu(recent); });
    file->addSeparator();
    addCommand(file, tr("&Close"), QKeySequence::Close, [this] { close(); });
    addCommand(file, tr("&Quit"), QKeySequence::Quit, [this] { QApplication::closeAllWindows(); });

    // Cut, copy and paste go through the grid, which also handles them inside the cell editor.
    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    undoAction_ = addCommand(edit, tr("&Undo"), QKeySequence::Undo, [this] { undo(); });
    redoAction_ = addCommand(edit, tr("&Redo"), QKeySequence::Redo, [this] { redo(); });
    edit->addSeparator();
    QAction* cutAction = addCommand(edit, tr("Cu&t"), QKeySequence::Cut, [this] { grid_->cutSelection(); });
    QAction* copyAction = addCommand(edit, tr("&Copy"), QKeySequence::Copy, [this] { grid_->copySelection(); });
    QAction* pasteAction = addCommand(edit, tr("&Paste"), QKeySequence::Paste, [this] { grid_->pasteAtCursor(); });
    QMenu* pasteSpecial = edit->addMenu(tr("Paste &Special"));
    addCommand(pasteSpecial, tr("&Values"), QKeySequence(), [this] { grid_->pasteSpecialAtCursor(PasteMode::Values); });
    addCommand(pasteSpecial, tr("&Formulas"), QKeySequence(), [this] { grid_->pasteSpecialAtCursor(PasteMode::Formulas); });
    addCommand(pasteSpecial, tr("F&ormats"), QKeySequence(), [this] { grid_->pasteSpecialAtCursor(PasteMode::Formats); });
    addCommand(edit, tr("Find and &Replace..."), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F), [this] { findReplaceCommand(); });
    addCommand(edit, tr("Clear &Contents"), QKeySequence::Delete, [this] { grid_->clearSelection(); });
    edit->addSeparator();
    addCommand(edit, tr("Select &All"), QKeySequence::SelectAll, [this] { grid_->selectAll(); });
    edit->addSeparator();
    addCommand(edit, tr("Fill &Down"), QKeySequence(Qt::CTRL | Qt::Key_D), [this] { fillDown(); });
    addCommand(edit, tr("Fill &Right"), QKeySequence(Qt::CTRL | Qt::Key_R), [this] { fillRight(); });
    addCommand(edit, tr("Clear &Formats"), QKeySequence(), [this] { clearFormats(); });
    edit->addSeparator();
    addCommand(edit, tr("&Find..."), QKeySequence::Find, [this] { findCommand(); });
    addCommand(edit, tr("Find &Next"), QKeySequence(Qt::Key_F3), [this] { findNext(); });  // Cmd+G is Go to Cell
    addCommand(edit, tr("&Go to Cell..."), QKeySequence(Qt::CTRL | Qt::Key_G), [this] {
        if (!session_->workbook()) return;
        bool ok = false;
        const QString reference = QInputDialog::getText(this, tr("Go to Cell"), tr("Cell or range (for example B7 or A1:C3):"),
                                                        QLineEdit::Normal, QString(), &ok);
        if (ok) goToCell(reference);
    });

    QMenu* format = menuBar()->addMenu(tr("F&ormat"));
    QAction* boldAction = addCommand(format, tr("&Bold"), QKeySequence(Qt::CTRL | Qt::Key_B), [this] { toggleBold(); });
    QAction* italicAction =
        addCommand(format, tr("&Italic"), QKeySequence(Qt::CTRL | Qt::Key_I), [this] { toggleItalic(); });
    QAction* underlineAction = addCommand(format, tr("&Underline"), QKeySequence(Qt::CTRL | Qt::Key_U), [this] {
        StylePatch patch;
        patch.underline = !activeStyle().underline;
        formatSelection(patch);
    });
    addCommand(format, tr("&Strikethrough"), QKeySequence(), [this] {
        StylePatch patch;
        patch.strikethrough = !activeStyle().strikethrough;
        formatSelection(patch);
    });
    addCommand(format, tr("&Wrap Text"), QKeySequence(), [this] {
        StylePatch patch;
        patch.wrap = !activeStyle().wrap;
        formatSelection(patch);
    });
    format->addSeparator();
    addCommand(format, tr("Align &Top"), QKeySequence(), [this] {
        StylePatch patch;
        patch.vertical = VerticalAlign::Top;
        formatSelection(patch);
    });
    addCommand(format, tr("Align &Middle"), QKeySequence(), [this] {
        StylePatch patch;
        patch.vertical = VerticalAlign::Middle;
        formatSelection(patch);
    });
    addCommand(format, tr("Align &Bottom"), QKeySequence(), [this] {
        StylePatch patch;
        patch.vertical = VerticalAlign::Bottom;
        formatSelection(patch);
    });
    format->addSeparator();
    QAction* alignLeft = addCommand(format, tr("Align &Left"), QKeySequence(), [this] {
        StylePatch patch;
        patch.align = HorizontalAlign::Left;
        formatSelection(patch);
    });
    QAction* alignCentre = addCommand(format, tr("Align &Centre"), QKeySequence(), [this] {
        StylePatch patch;
        patch.align = HorizontalAlign::Center;
        formatSelection(patch);
    });
    QAction* alignRight = addCommand(format, tr("Align &Right"), QKeySequence(), [this] {
        StylePatch patch;
        patch.align = HorizontalAlign::Right;
        formatSelection(patch);
    });
    format->addSeparator();
    QAction* numberGeneral = addCommand(format, tr("&General Number"), QKeySequence(), [this] {
        StylePatch patch;
        patch.number = NumberFormat{};
        formatSelection(patch);
    });
    QAction* numberFixed = addCommand(format, tr("&Number (2 decimals)"), QKeySequence(), [this] {
        StylePatch patch;
        patch.number = NumberFormat{NumberFormatKind::Fixed, 2, true};
        formatSelection(patch);
    });
    QAction* numberPercent = addCommand(format, tr("&Percent"), QKeySequence(), [this] {
        StylePatch patch;
        patch.number = NumberFormat{NumberFormatKind::Percent, 0, false};
        formatSelection(patch);
    });
    addCommand(format, tr("&Date (yyyy-mm-dd)"), QKeySequence(), [this] {
        StylePatch patch;
        patch.number = NumberFormat{NumberFormatKind::Date, 0, false};
        formatSelection(patch);
    });
    format->addSeparator();
    QAction* textColour =
        addCommand(format, tr("&Text Colour..."), QKeySequence(), [this] { chooseTextColour(); });
    addCommand(format, tr("&Automatic Text Colour"), QKeySequence(), [this] {
        StylePatch patch;
        patch.textColor = 0;  // black in light cells, the palette's text colour in dark cells
        formatSelection(patch);
    });
    QAction* fillColour =
        addCommand(format, tr("&Background Colour..."), QKeySequence(), [this] { chooseFillColour(); });
    addCommand(format, tr("No &Background"), QKeySequence(), [this] {
        StylePatch patch;
        patch.clearFill = true;
        formatSelection(patch);
    });
    format->addSeparator();
    format->addSeparator();
    addCommand(format, tr("Column &Width..."), QKeySequence(), [this] { chooseColumnWidth(); });
    addCommand(format, tr("Row &Height..."), QKeySequence(), [this] { chooseRowHeight(); });
    format->addSeparator();
    QMenu* borders = format->addMenu(tr("&Borders"));
    const auto borderCommand = [this, addCommand](QMenu* menu, const QString& text, Borders edges) {
        addCommand(menu, text, QKeySequence(), [this, edges] {
            StylePatch patch;
            patch.borders = edges;
            formatSelection(patch);
        });
    };
    borderCommand(borders, tr("&All Borders"), Borders{true, true, true, true});
    borderCommand(borders, tr("&Bottom Border"), Borders{false, true, false, false});
    borderCommand(borders, tr("&Top Border"), Borders{true, false, false, false});
    borderCommand(borders, tr("&Left Border"), Borders{false, false, true, false});
    borderCommand(borders, tr("&Right Border"), Borders{false, false, false, true});
    borderCommand(borders, tr("&No Borders"), Borders{});
    format->addSeparator();
    addCommand(format, tr("&Hide Rows"), QKeySequence(), [this] { setRowsHiddenInSelection(true); });
    addCommand(format, tr("&Show Rows"), QKeySequence(), [this] { setRowsHiddenInSelection(false); });
    addCommand(format, tr("Hide &Columns"), QKeySequence(), [this] { setColumnsHiddenInSelection(true); });
    addCommand(format, tr("Show &Columns"), QKeySequence(), [this] { setColumnsHiddenInSelection(false); });
    format->addSeparator();
    addCommand(format, tr("&Clear Formatting"), QKeySequence(), [this] {
        StylePatch patch;
        patch.bold = false;
        patch.italic = false;
        patch.textColor = 0x000000;
        patch.clearFill = true;
        patch.align = HorizontalAlign::General;
        patch.number = NumberFormat{};
        formatSelection(patch);
    });

    QMenu* insert = menuBar()->addMenu(tr("&Insert"));
    addCommand(insert, tr("Insert &Rows Above"), QKeySequence(), [this] { insertRowsAtSelection(); });
    addCommand(insert, tr("Insert &Columns Left"), QKeySequence(), [this] { insertColumnsAtSelection(); });
    insert->addSeparator();
    addCommand(insert, tr("Delete &Rows"), QKeySequence(), [this] { deleteRowsAtSelection(); });
    addCommand(insert, tr("Delete &Columns"), QKeySequence(), [this] { deleteColumnsAtSelection(); });

    QMenu* sheet = menuBar()->addMenu(tr("&Sheet"));
    addCommand(sheet, tr("&Add Sheet"), QKeySequence(), [this] { addSheet(); });
    addCommand(sheet, tr("&Rename Sheet..."), QKeySequence(), [this] { renameCurrentSheetWithDialog(); });
    addCommand(sheet, tr("&Delete Sheet"), QKeySequence(), [this] { deleteCurrentSheet(); });
    sheet->addSeparator();
    addCommand(sheet, tr("&Duplicate Sheet"), QKeySequence(), [this] { duplicateCurrentSheet(); });
    addCommand(sheet, tr("Move &Left"), QKeySequence(), [this] { moveCurrentSheet(-1); });
    addCommand(sheet, tr("Move &Right"), QKeySequence(), [this] { moveCurrentSheet(1); });
    addCommand(sheet, tr("&Hide Sheet"), QKeySequence(), [this] { setCurrentSheetHidden(true); });
    addCommand(sheet, tr("Sho&w Sheet..."), QKeySequence(), [this] { chooseHiddenSheet(); });

    QMenu* view = menuBar()->addMenu(tr("&View"));
    QAction* formulaBarAction = view->addAction(tr("&Formula Bar"));
    formulaBarAction->setCheckable(true);
    formulaBarAction->setChecked(true);
    connect(formulaBarAction, &QAction::toggled, this, [this](bool shown) { formulaRow_->setVisible(shown); });
    view->addSeparator();
    addCommand(view, tr("Enter &Full Screen"), QKeySequence(Qt::CTRL | Qt::META | Qt::Key_F), [this] {
        if (isFullScreen()) {
            showNormal();
        } else {
            showFullScreen();
        }
    });
    QAction* gridlinesAction = view->addAction(tr("Show &Gridlines"));
    gridlinesAction->setCheckable(true);
    gridlinesAction->setChecked(true);
    connect(gridlinesAction, &QAction::toggled, this, [this](bool shown) { grid_->setShowGridlines(shown); });
    view->addSeparator();
    // Zoom steps follow the usual spreadsheet levels; the status bar shows the current zoom.
    const auto zoomBy = [this](double factor) { grid_->setZoom(grid_->zoom() * factor); };
    QAction* zoomIn = view->addAction(tr("Zoom &In"));
    zoomIn->setShortcut(QKeySequence::ZoomIn);
    connect(zoomIn, &QAction::triggered, this, [zoomBy] { zoomBy(1.25); });
    QAction* zoomOut = view->addAction(tr("Zoom &Out"));
    zoomOut->setShortcut(QKeySequence::ZoomOut);
    connect(zoomOut, &QAction::triggered, this, [zoomBy] { zoomBy(0.8); });
    QAction* actualSize = view->addAction(tr("&Actual Size"));
    actualSize->setShortcut(Qt::CTRL | Qt::Key_0);
    connect(actualSize, &QAction::triggered, this, [this] { grid_->setZoom(1.0); });
    QAction* headersAction = view->addAction(tr("Show &Headers"));
    headersAction->setCheckable(true);
    headersAction->setChecked(true);
    connect(headersAction, &QAction::toggled, this, [this](bool shown) { grid_->setShowHeaders(shown); });
    view->addAction(tr("Gridline &Colour..."), [this] {
        const QColor colour = QColorDialog::getColor(grid_->gridlineColour(), this, tr("Gridline Colour"));
        if (colour.isValid()) grid_->setGridlineColour(colour);
    });
    view->addAction(tr("&Default Gridline Colour"), [this] { grid_->setGridlineColour(QColor()); });
    QAction* darkAction = view->addAction(tr("&Dark Appearance"));
    darkAction->setCheckable(true);
    connect(darkAction, &QAction::toggled, this, [this](bool dark) { grid_->setDarkAppearance(dark); });
    QAction* formulasAction = view->addAction(tr("Show &Formulas"));
    formulasAction->setCheckable(true);
    connect(formulasAction, &QAction::toggled, this, [this](bool shown) { grid_->setShowFormulas(shown); });
    statusBarAction_ = view->addAction(tr("&Status Bar"));
    statusBarAction_->setCheckable(true);
    statusBarAction_->setChecked(true);
    connect(statusBarAction_, &QAction::toggled, this, [this](bool shown) { statusBar()->setVisible(shown); });

    QMenu* window = menuBar()->addMenu(tr("&Window"));
    connect(window, &QMenu::aboutToShow, this, [this, window] { populateWindowMenu(window); });

    // The toolbar holds the most used commands. Each button is the same action as its menu item.
    toolbar_ = new QToolBar(tr("Toolbar"), this);
    toolbar_->setObjectName("mainToolBar");
    toolbar_->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    toolbar_->setMovable(false);
    // The toolbar label is short; a button without a standard icon shows its label only.
    const auto labelled = [](QAction* action, const QString& label, QStyle::StandardPixmap icon = {},
                             bool hasIcon = false) {
        action->setIconText(label);
        if (hasIcon) action->setIcon(QApplication::style()->standardIcon(icon));
        return action;
    };
    toolbar_->addAction(labelled(newAction, tr("New"), QStyle::SP_FileIcon, true));
    toolbar_->addAction(labelled(openAction, tr("Open"), QStyle::SP_DialogOpenButton, true));
    toolbar_->addAction(labelled(saveAction, tr("Save"), QStyle::SP_DialogSaveButton, true));
    toolbar_->addSeparator();
    toolbar_->addAction(labelled(undoAction_, tr("Undo"), QStyle::SP_ArrowBack, true));
    toolbar_->addAction(labelled(redoAction_, tr("Redo"), QStyle::SP_ArrowForward, true));
    toolbar_->addSeparator();
    toolbar_->addAction(labelled(cutAction, tr("Cut")));
    toolbar_->addAction(labelled(copyAction, tr("Copy")));
    toolbar_->addAction(labelled(pasteAction, tr("Paste")));
    toolbar_->addSeparator();
    toolbar_->addAction(labelled(boldAction, tr("B")));
    toolbar_->addAction(labelled(italicAction, tr("I")));
    toolbar_->addSeparator();
    toolbar_->addAction(labelled(alignLeft, tr("Left")));
    toolbar_->addAction(labelled(alignCentre, tr("Centre")));
    toolbar_->addAction(labelled(alignRight, tr("Right")));
    toolbar_->addSeparator();
    textColourAction_ = textColour;
    fillColourAction_ = fillColour;
    toolbar_->addAction(labelled(textColour, tr("A")));
    toolbar_->addAction(labelled(fillColour, tr("Fill")));
    toolbar_->addSeparator();
    toolbar_->addAction(labelled(numberGeneral, tr("General")));
    toolbar_->addAction(labelled(numberFixed, tr("0.00")));
    toolbar_->addAction(labelled(numberPercent, tr("%")));
    addToolBar(toolbar_);
    view->addAction(toolbar_->toggleViewAction());

    // Sheet tabs, then the name box and formula bar, then the grid. The cell line is in the status bar.
    tabs_->setObjectName("sheetTabs");
    tabs_->installEventFilter(this);
    tabs_->setExpanding(false);
    grid_->setObjectName("grid");
    formulaBar_->setObjectName("formulaBar");
    formulaBar_->installEventFilter(this);
    nameBox_->setObjectName("nameBox");
    nameBox_->setMinimumWidth(80);
    formulaRow_ = new QWidget(this);
    auto* formulaRow = new QHBoxLayout(formulaRow_);
    formulaRow->setContentsMargins(4, 2, 4, 2);
    formulaRow->addWidget(nameBox_);
    formulaRow->addWidget(formulaBar_, 1);
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(tabs_);
    layout->addWidget(formulaRow_);
    layout->addWidget(grid_, 1);
    setCentralWidget(central);

    status_->setObjectName("cellStatus");
    statusBar()->addPermanentWidget(status_);
    selectionSummary_ = new QLabel;
    selectionSummary_->setObjectName("selectionSummary");
    statusBar()->addPermanentWidget(selectionSummary_);
    zoomLabel_ = new QLabel;
    zoomLabel_->setObjectName("zoomLevel");
    statusBar()->addPermanentWidget(zoomLabel_);
    connect(grid_, &GridView::zoomChanged, this, [this](double zoom) {
        zoomLabel_->setText(tr("%1%").arg(std::lround(zoom * 100)));
    });
    zoomLabel_->setText(tr("100%"));

    connect(tabs_, &QTabBar::currentChanged, this, [this](int index) {
        if (index >= 0) showSheet(SheetId{tabs_->tabData(index).toUInt()});
    });

    // The session tells the grid when the workbook is about to be replaced, so the grid can detach from it.
    connect(session_, &DocumentSession::aboutToReplace, this, [this] { grid_->detach(); });
    connect(session_, &DocumentSession::replaced, this, &MainWindow::refreshSheets);

    connect(grid_, &GridView::currentCellChanged, this, [this](CellAddress) {
        updateFormulaBar();
        updateStatus();
    });
    // The formula bar shows the cell editor's text while a cell is being edited, and the cell's input otherwise.
    connect(grid_, &GridView::editTextChanged, this, [this](const QString& text) {
        if (formulaBar_->text() == text) return;  // the user is typing here; keep the cursor where it is
        formulaBar_->blockSignals(true);
        formulaBar_->setText(text);
        formulaBar_->blockSignals(false);
    });
    connect(grid_, &GridView::commandFailed, this, [this](const QString& action, const EngineError& error) {
        reportError(action, error);
    });
    connect(grid_, &GridView::workbookChanged, this, [this] {
        updateCommands();
        updateFormulaBar();
        updateStatus();
        setWindowModified(session_->hasUnsavedChanges());
    });
    connect(formulaBar_, &QLineEdit::textEdited, this, [this](const QString& text) { grid_->setEditText(text); });
    connect(formulaBar_, &QLineEdit::returnPressed, this, [this] {
        if (grid_->commitEdit()) grid_->setFocus();
    });

    if (auto created = session_->newWorkbook(); !created) reportError(tr("Create workbook"), created.error());
    grid_->setFocus();

    // Recovery copies are written at the interval set in Preferences while there are unsaved changes (FR-F11).
    connect(autosave_, &QTimer::timeout, this, [this] { autosave(); });
    applyRecoverySettings();
}

void MainWindow::startRecoveryService() {
    offerRecovery();
    autosave_->start();
}

void MainWindow::offerRecovery() {
    const QStringList files = session_->recoveryFiles();
    if (files.isEmpty()) return;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setText(tr("Recover unsaved work?"));
    box.setInformativeText(tr("A copy of a workbook that was not saved was found. Recover it, or discard it."));
    QPushButton* recover = box.addButton(tr("Recover"), QMessageBox::AcceptRole);
    QPushButton* discard = box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
    box.setDefaultButton(recover);
    box.exec();
    if (box.clickedButton() == recover) {
        if (auto recovered = session_->recover(files.first()); !recovered) {
            reportError(tr("Recover"), recovered.error());
        } else {
            refreshSheets();
        }
    } else if (box.clickedButton() == discard) {
        session_->discardRecoveryFiles();
    }
}

void MainWindow::autosave() {
    if (auto written = session_->writeRecoveryCopy(); !written) {
        statusBar()->showMessage(tr("The recovery copy could not be written."), 10000);
    }
}

MainWindow::~MainWindow() {
    openWindows().removeAll(this);
    grid_->detach();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    // Escape in the formula bar cancels the edit, as it does in the cell.
    if (watched == formulaBar_ && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        grid_->cancelEdit();
        grid_->setFocus();
        return true;
    }
    // A double-click on a sheet tab renames that sheet (FR-W01).
    if (watched == tabs_ && event->type() == QEvent::MouseButtonDblClick) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const int index = tabs_->tabAt(mouse->position().toPoint());
        if (index >= 0) {
            tabs_->setCurrentIndex(index);
            renameCurrentSheetWithDialog();
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::newDocument() {
    MainWindow* window = createWindow();
    window->show();
}

void MainWindow::openDocument() {
    const QString file = QFileDialog::getOpenFileName(this, tr("Open"), QString(), tr(kOdsFilter));
    if (file.isEmpty()) return;
    openPath(file);
}

// Opens a file in this window when it is empty and unchanged, and in a new window otherwise.
void MainWindow::openPath(const QString& file) {
    MainWindow* target = isPristine() ? this : createWindow();
    if (target != this) target->show();
    if (auto opened = target->session_->open(file); !opened) {
        target->reportError(tr("Open %1").arg(file), opened.error());
        if (target != this) target->close();
        return;
    }
    // A file from a newer version opens read-only, and the window says so (FR-F13).
    if (target->session_->workbook() && target->session_->workbook()->isReadOnly()) {
        target->statusBar()->showMessage(tr("Read-only: this file was made by a newer version of this application."));
    }
    rememberRecentFile(file);
}

bool MainWindow::isPristine() const {
    return session_->path().isEmpty() && !session_->hasUnsavedChanges();
}

// A new window with an empty workbook and its own autosave. Recovery is offered only by the first window.
MainWindow* MainWindow::createWindow() {
    auto* window = new MainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->autosave_->start();
    return window;
}

void MainWindow::saveCopyAs() {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    const QString file = QFileDialog::getSaveFileName(this, tr("Save a Copy"), session_->path(), tr(kOdsFilter));
    if (file.isEmpty()) return;
    if (auto copied = session_->saveCopy(file); !copied) reportError(tr("Save a copy to %1").arg(file), copied.error());
}

void MainWindow::populateWindowMenu(QMenu* menu) {
    menu->clear();
    QAction* minimise = menu->addAction(tr("&Minimise"));
    minimise->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
    connect(minimise, &QAction::triggered, this, [this] { showMinimized(); });
    QAction* zoom = menu->addAction(tr("&Zoom"));
    connect(zoom, &QAction::triggered, this, [this] {
        if (isMaximized()) {
            showNormal();
        } else {
            showMaximized();
        }
    });
    menu->addSeparator();
    for (MainWindow* other : openWindows()) {
        QAction* item = menu->addAction(documentName(other->session_->path()) + (other->session_->hasUnsavedChanges() ? QStringLiteral(" *") : QString()));
        item->setCheckable(true);
        item->setChecked(other == this);
        connect(item, &QAction::triggered, other, [other] {
            other->showNormal();
            other->raise();
            other->activateWindow();
        });
    }
}

void MainWindow::populateRecentMenu(QMenu* menu) {
    menu->clear();
    const QStringList files = recentFileList();
    if (files.isEmpty()) {
        menu->addAction(tr("No Recent Files"))->setEnabled(false);
        return;
    }
    for (const QString& file : files) {
        QAction* item = menu->addAction(QFileInfo(file).fileName());
        item->setToolTip(file);
        connect(item, &QAction::triggered, this, [this, file] { openPath(file); });
    }
    menu->addSeparator();
    connect(menu->addAction(tr("Clear Menu")), &QAction::triggered, this, [] {
        QSettings().remove(QStringLiteral("recentFiles"));
    });
}

bool MainWindow::saveDocument() {
    if (grid_->isEditing() && !grid_->commitEdit()) return false;
    if (session_->path().isEmpty()) return saveDocumentAs();
    if (auto saved = session_->save(); !saved) {
        reportError(tr("Save"), saved.error());
        return false;
    }
    setWindowModified(session_->hasUnsavedChanges());
    return true;
}

bool MainWindow::saveDocumentAs() {
    if (grid_->isEditing() && !grid_->commitEdit()) return false;
    const QString file = QFileDialog::getSaveFileName(this, tr("Save As"), session_->path(), tr(kOdsFilter));
    if (file.isEmpty()) return false;
    if (auto saved = session_->saveAs(file); !saved) {
        reportError(tr("Save %1").arg(file), saved.error());
        return false;
    }
    setWindowModified(session_->hasUnsavedChanges());
    return true;
}

void MainWindow::undo() {
    if (grid_->isEditing()) grid_->cancelEdit();
    if (!session_->workbook()) return;
    if (auto done = session_->workbook()->undo(); !done) reportError(tr("Undo"), done.error());
    refreshSheets();
}

void MainWindow::redo() {
    if (grid_->isEditing()) grid_->cancelEdit();
    if (!session_->workbook()) return;
    if (auto done = session_->workbook()->redo(); !done) reportError(tr("Redo"), done.error());
    refreshSheets();
}

void MainWindow::importCsv() {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    const QString file = QFileDialog::getOpenFileName(this, tr("Import Text"), QString(),
                                                      tr("Text files (*.csv *.tsv *.txt)"));
    if (file.isEmpty()) return;
    CsvOptionsDialog dialog(true, file.endsWith(".tsv", Qt::CaseInsensitive), this);
    if (dialog.exec() != QDialog::Accepted) return;

    const auto imported = session_->workbook()->importCsv(std::filesystem::path(file.toUtf8().toStdString()),
                                                          dialog.options());
    if (!imported) {
        reportError(tr("Import %1").arg(file), imported.error());
        return;
    }
    currentSheet_ = imported.value();  // select the new sheet after the tabs are rebuilt
    refreshSheets();
}

void MainWindow::exportCsv() {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    const QString file = QFileDialog::getSaveFileName(this, tr("Export Text"), QString(),
                                                      tr("Comma separated (*.csv);;Tab separated (*.tsv)"));
    if (file.isEmpty()) return;
    CsvOptionsDialog dialog(false, file.endsWith(".tsv", Qt::CaseInsensitive), this);
    if (dialog.exec() != QDialog::Accepted) return;

    if (auto exported = session_->workbook()->exportCsv(currentSheet_, std::filesystem::path(file.toUtf8().toStdString()),
                                                        dialog.options());
        !exported) {
        reportError(tr("Export %1").arg(file), exported.error());
    }
}

// Writes the current sheet as Markdown or HTML. The format is chosen from the file name's extension in the dialog.
void MainWindow::exportTextFile(const QString& title, const QString& filter, const QString& extension, Workbook::ExportFormat format) {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    QString file = QFileDialog::getSaveFileName(this, title, QString(), filter);
    if (file.isEmpty()) return;
    if (!file.endsWith(extension, Qt::CaseInsensitive)) file += extension;
    const auto path = std::filesystem::path(file.toUtf8().toStdString());
    const auto written = format == Workbook::ExportFormat::Markdown ? session_->workbook()->exportMarkdown(currentSheet_, path)
                                                                     : session_->workbook()->exportHtml(currentSheet_, path);
    if (!written) reportError(tr("Export %1").arg(file), written.error());
}

// The current sheet as an HTML document, for PDF and printing.
QTextDocument* MainWindow::sheetDocument() {
    auto html = session_->workbook() ? session_->workbook()->sheetAsHtml(currentSheet_) : Result<std::string>(EngineError{EngineError::Code::NoSuchSheet, "no sheet"});
    if (!html) {
        reportError(tr("Print"), html.error());
        return nullptr;
    }
    auto* document = new QTextDocument(this);
    document->setHtml(QString::fromUtf8(html.value().data(), static_cast<qsizetype>(html.value().size())));
    return document;
}

void MainWindow::exportPdf() {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    QString file = QFileDialog::getSaveFileName(this, tr("Export PDF"), QString(), tr("PDF (*.pdf)"));
    if (file.isEmpty()) return;
    if (!file.endsWith(".pdf", Qt::CaseInsensitive)) file += ".pdf";
    std::unique_ptr<QTextDocument> document(sheetDocument());
    if (!document) return;
    printer_.setOutputFormat(QPrinter::PdfFormat);
    printer_.setOutputFileName(file);
    document->print(&printer_);
    printer_.setOutputFormat(QPrinter::NativeFormat);
}

void MainWindow::printSheet() {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    std::unique_ptr<QTextDocument> document(sheetDocument());
    if (!document) return;
    QPrintDialog dialog(&printer_, this);
    if (dialog.exec() != QDialog::Accepted) return;
    document->print(&printer_);
}

// Title, author and description, saved with the document (FR-W04). They are undoable like any change.
// Preferences (FR-F10, FR-F11): the backup copies kept per document and the recovery interval. Saved in
// QSettings and applied to every open window.
void MainWindow::preferences() {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Preferences"));
    QSettings settings;
    auto* form = new QFormLayout(&dialog);
    auto* backups = new QSpinBox;
    backups->setObjectName("backupsKept");
    backups->setRange(1, 50);
    backups->setValue(settings.value(QStringLiteral("backups/kept"), 5).toInt());
    auto* interval = new QSpinBox;
    interval->setObjectName("recoveryMinutes");
    interval->setRange(1, 60);
    interval->setSuffix(tr(" min"));
    interval->setValue(settings.value(QStringLiteral("recovery/intervalMinutes"), 1).toInt());
    form->addRow(tr("Backup copies kept per document:"), backups);
    form->addRow(tr("Save recovery copies every:"), interval);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    settings.setValue(QStringLiteral("backups/kept"), backups->value());
    settings.setValue(QStringLiteral("recovery/intervalMinutes"), interval->value());
    for (MainWindow* window : openWindows()) window->applyRecoverySettings();
}

// Reads the settings into this window's backup count and recovery timer.
void MainWindow::applyRecoverySettings() {
    QSettings settings;
    session_->setBackupsKept(settings.value(QStringLiteral("backups/kept"), 5).toInt());
    autosave_->setInterval(settings.value(QStringLiteral("recovery/intervalMinutes"), 1).toInt() * 60 * 1000);
}

void MainWindow::documentProperties() {
    Workbook* book = session_->workbook();
    if (!book) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Document Properties"));
    auto* form = new QFormLayout(&dialog);
    const Workbook::DocumentProperties current = book->properties();
    auto* title = new QLineEdit(QString::fromStdString(current.title));
    title->setObjectName("propertyTitle");
    auto* author = new QLineEdit(QString::fromStdString(current.author));
    author->setObjectName("propertyAuthor");
    auto* description = new QPlainTextEdit(QString::fromStdString(current.description));
    description->setObjectName("propertyDescription");
    form->addRow(tr("Title:"), title);
    form->addRow(tr("Author:"), author);
    form->addRow(tr("Description:"), description);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    if (auto set = book->setProperties(Workbook::DocumentProperties{title->text().toUtf8().toStdString(),
                                                                    author->text().toUtf8().toStdString(),
                                                                    description->toPlainText().toUtf8().toStdString()});
        !set) {
        reportError(tr("Document properties"), set.error());
    }
}

void MainWindow::pageSetup() {
    QPageSetupDialog dialog(&printer_, this);
    dialog.exec();
}

void MainWindow::formatSelection(const StylePatch& patch) {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    if (auto formatted = session_->workbook()->formatRange(currentSheet_, grid_->selection(), patch); !formatted) {
        reportError(tr("Format"), formatted.error());
    }
    updateColourSwatches();
}

// A small bar in the given colour, drawn under a toolbar label. A missing colour is a bar outlined in grey.
static QIcon colourSwatch(std::optional<QColor> colour) {
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    const QRect bar(1, 11, 14, 4);
    if (colour) {
        painter.fillRect(bar, *colour);
    } else {
        painter.setPen(Qt::gray);
        painter.drawRect(bar);
    }
    return QIcon(pixmap);
}

void MainWindow::updateColourSwatches() {
    if (!textColourAction_ || !fillColourAction_) return;
    const CellStyle style = activeStyle();
    // Text colour 0 is the automatic colour, which is black in light cells.
    textColourAction_->setIcon(colourSwatch(QColor(static_cast<int>((style.textColor >> 16) & 0xff),
                                                   static_cast<int>((style.textColor >> 8) & 0xff),
                                                   static_cast<int>(style.textColor & 0xff))));
    std::optional<QColor> fill;
    if (style.fillColor) {
        fill = QColor(static_cast<int>((*style.fillColor >> 16) & 0xff), static_cast<int>((*style.fillColor >> 8) & 0xff),
                      static_cast<int>(*style.fillColor & 0xff));
    }
    fillColourAction_->setIcon(colourSwatch(fill));
}

CellStyle MainWindow::activeStyle() const {
    if (!session_->workbook()) return CellStyle{};
    const auto cell = session_->workbook()->cell(currentSheet_, grid_->currentCell());
    return cell ? session_->workbook()->style(cell.value().style) : CellStyle{};
}

void MainWindow::toggleBold() {
    StylePatch patch;
    patch.bold = !activeStyle().bold;
    formatSelection(patch);
}

void MainWindow::toggleItalic() {
    StylePatch patch;
    patch.italic = !activeStyle().italic;
    formatSelection(patch);
}

void MainWindow::chooseTextColour() {
    const QColor colour = QColorDialog::getColor(QColor(Qt::black), this, tr("Text Colour"));
    if (!colour.isValid()) return;
    StylePatch patch;
    patch.textColor = static_cast<std::uint32_t>(colour.rgb() & 0xFFFFFF);
    formatSelection(patch);
}

void MainWindow::chooseFillColour() {
    const QColor colour = QColorDialog::getColor(QColor(Qt::white), this, tr("Background Colour"));
    if (!colour.isValid()) return;
    StylePatch patch;
    patch.fillColor = static_cast<std::uint32_t>(colour.rgb() & 0xFFFFFF);
    formatSelection(patch);
}

void MainWindow::addSheet() {
    Workbook* book = session_->workbook();
    if (!book) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    // The first free name in the series Sheet1, Sheet2, ...
    const auto existing = book->sheets();
    std::string name;
    for (int number = static_cast<int>(existing.size()) + 1;; ++number) {
        name = "Sheet" + std::to_string(number);
        const bool taken = std::any_of(existing.begin(), existing.end(),
                                       [&](const SheetInfo& info) { return info.name == name; });
        if (!taken) break;
    }
    auto added = book->addSheet(name);
    if (!added) {
        reportError(tr("Add sheet"), added.error());
        return;
    }
    currentSheet_ = added.value();  // the new sheet is shown
    refreshSheets();
}

void MainWindow::renameCurrentSheet(const QString& name) {
    Workbook* book = session_->workbook();
    if (!book) return;
    if (auto renamed = book->renameSheet(currentSheet_, name.trimmed().toStdString()); !renamed) {
        reportError(tr("Rename sheet"), renamed.error());
    }
    refreshSheets();
}

void MainWindow::duplicateCurrentSheet() {
    Workbook* book = session_->workbook();
    if (!book) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    auto copy = book->duplicateSheet(currentSheet_);
    if (!copy) {
        reportError(tr("Duplicate sheet"), copy.error());
        return;
    }
    currentSheet_ = copy.value();
    refreshSheets();
}

// Moves the current sheet one place left (-1) or right (+1) among all sheets, hidden ones included.
void MainWindow::moveCurrentSheet(int step) {
    Workbook* book = session_->workbook();
    if (!book) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    const auto sheets = book->sheets();
    const auto position = std::find_if(sheets.begin(), sheets.end(), [&](const SheetInfo& s) { return s.id == currentSheet_; });
    if (position == sheets.end()) return;
    const long target = (position - sheets.begin()) + step;
    if (target < 0 || target >= static_cast<long>(sheets.size())) return;
    if (auto moved = book->moveSheet(currentSheet_, static_cast<std::size_t>(target)); !moved) {
        reportError(tr("Move sheet"), moved.error());
    }
    refreshSheets();
}

void MainWindow::setCurrentSheetHidden(bool hidden) {
    Workbook* book = session_->workbook();
    if (!book) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    if (auto set = book->setSheetHidden(currentSheet_, hidden); !set) {
        reportError(hidden ? tr("Hide sheet") : tr("Show sheet"), set.error());
        return;
    }
    refreshSheets();
}

// Asks which hidden sheet to show and shows it.
void MainWindow::chooseHiddenSheet() {
    Workbook* book = session_->workbook();
    if (!book) return;
    QStringList names;
    std::vector<SheetId> ids;
    for (const SheetInfo& info : book->sheets()) {
        if (!info.hidden) continue;
        names << QString::fromStdString(info.name);
        ids.push_back(info.id);
    }
    if (names.isEmpty()) {
        statusBar()->showMessage(tr("There are no hidden sheets."), 5000);
        return;
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Show Sheet"), tr("Sheet:"), names, 0, false, &ok);
    if (!ok) return;
    const int index = names.indexOf(chosen);
    if (index < 0) return;
    if (auto set = book->setSheetHidden(ids[static_cast<std::size_t>(index)], false); !set) {
        reportError(tr("Show sheet"), set.error());
        return;
    }
    currentSheet_ = ids[static_cast<std::size_t>(index)];
    refreshSheets();
}


void MainWindow::renameCurrentSheetWithDialog() {
    if (!session_->workbook()) return;
    bool ok = false;
    const QString current = tabs_->tabText(tabs_->currentIndex());
    const QString name = QInputDialog::getText(this, tr("Rename Sheet"), tr("Sheet name:"), QLineEdit::Normal, current, &ok);
    if (ok) renameCurrentSheet(name);
}

void MainWindow::deleteCurrentSheet() {
    Workbook* book = session_->workbook();
    if (!book) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    if (auto removed = book->removeSheet(currentSheet_); !removed) {
        reportError(tr("Delete sheet"), removed.error());
    }
    refreshSheets();  // when the sheet is gone, the first sheet is shown
}

namespace {

// Rows or columns are changed only for a selection that fits; a selection of whole columns is an error for now.
bool endEditingFirst(GridView* grid) { return !grid->isEditing() || grid->commitEdit(); }

}  // namespace

void MainWindow::insertRowsAtSelection() {
    if (!session_->workbook() || !endEditingFirst(grid_)) return;
    const RangeAddress area = grid_->selection();
    const std::uint32_t count = area.last.row - area.first.row + 1;
    if (auto done = session_->workbook()->insertRows(currentSheet_, area.first.row, count); !done) {
        reportError(tr("Insert rows"), done.error());
    }
}

void MainWindow::insertColumnsAtSelection() {
    if (!session_->workbook() || !endEditingFirst(grid_)) return;
    const RangeAddress area = grid_->selection();
    const auto count = static_cast<std::uint16_t>(area.last.column - area.first.column + 1);
    if (auto done = session_->workbook()->insertColumns(currentSheet_, area.first.column, count); !done) {
        reportError(tr("Insert columns"), done.error());
    }
}

void MainWindow::deleteRowsAtSelection() {
    if (!session_->workbook() || !endEditingFirst(grid_)) return;
    const RangeAddress area = grid_->selection();
    const std::uint32_t count = area.last.row - area.first.row + 1;
    if (auto done = session_->workbook()->deleteRows(currentSheet_, area.first.row, count); !done) {
        reportError(tr("Delete rows"), done.error());
    }
}

void MainWindow::deleteColumnsAtSelection() {
    if (!session_->workbook() || !endEditingFirst(grid_)) return;
    const RangeAddress area = grid_->selection();
    const auto count = static_cast<std::uint16_t>(area.last.column - area.first.column + 1);
    if (auto done = session_->workbook()->deleteColumns(currentSheet_, area.first.column, count); !done) {
        reportError(tr("Delete columns"), done.error());
    }
}

void MainWindow::fillDown() {
    if (!session_->workbook() || (grid_->isEditing() && !grid_->commitEdit())) return;
    const RangeAddress area = grid_->selection();
    if (area.first.row == area.last.row) return;  // nothing below the top row
    Workbook* book = session_->workbook();
    const RangeAddress top{area.first, CellAddress{area.first.row, area.last.column}};
    const auto payload = book->copy(currentSheet_, top);
    if (!payload) {
        reportError(tr("Fill down"), payload.error());
        return;
    }
    for (std::uint32_t row = area.first.row + 1; row <= area.last.row; ++row) {
        if (auto pasted = book->paste(currentSheet_, CellAddress{row, area.first.column}, payload.value()); !pasted) {
            reportError(tr("Fill down"), pasted.error());
            return;
        }
    }
    grid_->selectRange(area);
}

void MainWindow::fillRight() {
    if (!session_->workbook() || (grid_->isEditing() && !grid_->commitEdit())) return;
    const RangeAddress area = grid_->selection();
    if (area.first.column == area.last.column) return;  // nothing right of the left column
    Workbook* book = session_->workbook();
    const RangeAddress left{area.first, CellAddress{area.last.row, area.first.column}};
    const auto payload = book->copy(currentSheet_, left);
    if (!payload) {
        reportError(tr("Fill right"), payload.error());
        return;
    }
    for (std::uint16_t column = area.first.column + 1; column <= area.last.column; ++column) {
        if (auto pasted = book->paste(currentSheet_, CellAddress{area.first.row, column}, payload.value()); !pasted) {
            reportError(tr("Fill right"), pasted.error());
            return;
        }
    }
    grid_->selectRange(area);
}

void MainWindow::setFontFamily(const QString& family) {
    StylePatch patch;
    patch.fontFamily = family.toStdString();
    formatSelection(patch);
}

void MainWindow::setColumnWidthForSelection(std::uint32_t width) {
    if (!session_->workbook() || (grid_->isEditing() && !grid_->commitEdit())) return;
    const RangeAddress area = grid_->selection();
    for (std::uint32_t column = area.first.column; column <= area.last.column; ++column) {
        if (auto set = session_->workbook()->setColumnWidth(currentSheet_, static_cast<std::uint16_t>(column), width); !set) {
            reportError(tr("Column width"), set.error());
            return;
        }
    }
}

void MainWindow::setRowHeightForSelection(std::uint32_t height) {
    if (!session_->workbook() || (grid_->isEditing() && !grid_->commitEdit())) return;
    const RangeAddress area = grid_->selection();
    for (std::uint32_t row = area.first.row; row <= area.last.row; ++row) {
        if (auto set = session_->workbook()->setRowHeight(currentSheet_, row, height); !set) {
            reportError(tr("Row height"), set.error());
            return;
        }
    }
}

void MainWindow::chooseColumnWidth() {
    if (!session_->workbook()) return;
    bool ok = false;
    const int width = QInputDialog::getInt(this, tr("Column Width"), tr("Width in pixels:"), static_cast<int>(kDefaultColumnWidth),
                                           static_cast<int>(kMinColumnWidth), static_cast<int>(kMaxColumnWidth), 1, &ok);
    if (ok) setColumnWidthForSelection(static_cast<std::uint32_t>(width));
}

void MainWindow::chooseRowHeight() {
    if (!session_->workbook()) return;
    bool ok = false;
    const int height = QInputDialog::getInt(this, tr("Row Height"), tr("Height in pixels:"), static_cast<int>(kDefaultRowHeight),
                                            static_cast<int>(kMinRowHeight), static_cast<int>(kMaxRowHeight), 1, &ok);
    if (ok) setRowHeightForSelection(static_cast<std::uint32_t>(height));
}

namespace {

// Largest selection that rows or columns can be hidden in one command; each one is an undo step.
constexpr std::uint32_t kMaxHiddenAtOnce = 10'000;

}  // namespace

void MainWindow::setRowsHiddenInSelection(bool hidden) {
    if (!session_->workbook() || (grid_->isEditing() && !grid_->commitEdit())) return;
    const RangeAddress area = grid_->selection();
    Workbook* book = session_->workbook();
    if (hidden) {
        const std::uint32_t count = area.last.row - area.first.row + 1;
        if (count > kMaxHiddenAtOnce) {
            reportError(tr("Hide rows"), EngineError{EngineError::Code::OutOfRange, "too many rows selected"});
            return;
        }
        for (std::uint32_t row = area.first.row; row <= area.last.row; ++row) {
            if (auto set = book->setRowHidden(currentSheet_, row, true); !set) {
                reportError(tr("Hide rows"), set.error());
                return;
            }
        }
        return;
    }
    // Showing only touches rows that are hidden inside the selection.
    const auto hiddenRows = book->hiddenRows(currentSheet_);
    if (!hiddenRows) return;
    for (std::uint32_t row : hiddenRows.value()) {
        if (row < area.first.row || row > area.last.row) continue;
        if (auto set = book->setRowHidden(currentSheet_, row, false); !set) {
            reportError(tr("Show rows"), set.error());
            return;
        }
    }
}

void MainWindow::setColumnsHiddenInSelection(bool hidden) {
    if (!session_->workbook() || (grid_->isEditing() && !grid_->commitEdit())) return;
    const RangeAddress area = grid_->selection();
    Workbook* book = session_->workbook();
    if (hidden) {
        const std::uint32_t count = area.last.column - area.first.column + 1;
        if (count > kMaxHiddenAtOnce) {
            reportError(tr("Hide columns"), EngineError{EngineError::Code::OutOfRange, "too many columns selected"});
            return;
        }
        for (std::uint32_t column = area.first.column; column <= area.last.column; ++column) {
            if (auto set = book->setColumnHidden(currentSheet_, static_cast<std::uint16_t>(column), true); !set) {
                reportError(tr("Hide columns"), set.error());
                return;
            }
        }
        return;
    }
    const auto hiddenColumns = book->hiddenColumns(currentSheet_);
    if (!hiddenColumns) return;
    for (std::uint16_t column : hiddenColumns.value()) {
        if (column < area.first.column || column > area.last.column) continue;
        if (auto set = book->setColumnHidden(currentSheet_, column, false); !set) {
            reportError(tr("Show columns"), set.error());
            return;
        }
    }
}

void MainWindow::setFontSize(int points) {
    if (points < 1 || points > 400) return;
    StylePatch patch;
    patch.fontSize = static_cast<std::uint16_t>(points);
    formatSelection(patch);
}

// Clear Formats keeps the cells' contents and removes their style, in one undo step.
void MainWindow::clearFormats() {
    if (!session_->workbook() || (grid_->isEditing() && !grid_->commitEdit())) return;
    if (auto cleared = session_->workbook()->setStyle(currentSheet_, grid_->selection(), CellStyle{}); !cleared) {
        reportError(tr("Clear formats"), cleared.error());
    }
}

void MainWindow::findCommand() {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Find"), tr("Find:"), QLineEdit::Normal, findText_, &ok);
    if (!ok || text.isEmpty()) return;
    findText_ = text;
    findNext();
}

// Moves to the next cell after the cursor whose text contains the search text, wrapping to the start.
// Find and Replace (FR-E08): text, match case and whole cell options. Replaces in every cell of the current sheet.
void MainWindow::findReplaceCommand() {
    if (!session_->workbook()) return;
    if (grid_->isEditing() && !grid_->commitEdit()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Find and Replace"));
    auto* form = new QFormLayout(&dialog);
    auto* find = new QLineEdit(findText_);
    find->setObjectName("findText");
    auto* replace = new QLineEdit;
    replace->setObjectName("replaceText");
    auto* matchCase = new QCheckBox(tr("Match &case"));
    matchCase->setObjectName("matchCase");
    auto* wholeCell = new QCheckBox(tr("Whole &cell"));
    wholeCell->setObjectName("wholeCell");
    auto* regex = new QCheckBox(tr("Regular &expression"));
    regex->setObjectName("regex");
    form->addRow(tr("Find:"), find);
    form->addRow(tr("Replace with:"), replace);
    form->addRow(matchCase);
    form->addRow(wholeCell);
    form->addRow(regex);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* replaceAll = buttons->addButton(tr("Replace &All"), QDialogButtonBox::ActionRole);
    form->addRow(buttons);
    connect(replaceAll, &QPushButton::clicked, &dialog, [&] {
        FindOptions options;
        options.matchCase = matchCase->isChecked();
        options.wholeCell = wholeCell->isChecked();
        options.regex = regex->isChecked();
        replaceEverywhere(find->text(), replace->text(), options);
        findText_ = find->text();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

void MainWindow::replaceEverywhere(const QString& search, const QString& replacement, FindOptions options) {
    Workbook* book = session_->workbook();
    if (!book || search.isEmpty()) return;
    const auto changed = book->replaceAll(currentSheet_, search.toUtf8().toStdString(), replacement.toUtf8().toStdString(), options);
    if (!changed) {
        reportError(tr("Replace"), changed.error());
        return;
    }
    statusBar()->showMessage(tr("%1 cell(s) changed.").arg(changed.value()), 5000);
}

void MainWindow::findNext() {
    if (!session_->workbook()) return;
    if (findText_.isEmpty()) {
        findCommand();
        return;
    }
    const auto match = session_->workbook()->find(currentSheet_, findText_.toUtf8().toStdString(), grid_->currentCell());
    if (!match) {
        reportError(tr("Find"), match.error());
        return;
    }
    if (!match.value()) {
        statusBar()->showMessage(tr("No cell contains \"%1\".").arg(findText_), 5000);
        return;
    }
    grid_->setCurrentCell(*match.value());
}

void MainWindow::goToCell(const QString& reference) {
    const QStringList corners = reference.trimmed().split(QLatin1Char(':'));
    if (corners.isEmpty() || corners.size() > 2) {
        reportError(tr("Go to cell"), EngineError{EngineError::Code::OutOfRange, "not a cell or range"});
        return;
    }
    const auto first = parseA1(corners.first().toStdString());
    const auto last = corners.size() == 2 ? parseA1(corners.at(1).toStdString()) : first;
    if (!first || !last) {
        reportError(tr("Go to cell"), EngineError{EngineError::Code::OutOfRange, "not a cell or range"});
        return;
    }
    grid_->selectRange(RangeAddress{first.value(), last.value()});
}

// Sum, average and count of the selection (FR-U12). Large selections are not summed, to keep the window responsive.
void MainWindow::updateSelectionSummary() {
    selectionSummary_->clear();
    Workbook* book = session_->workbook();
    if (!book) return;
    const RangeAddress area = grid_->selection();
    if (area.first == area.last) return;
    const std::uint64_t cells = static_cast<std::uint64_t>(area.last.row - area.first.row + 1) *
                                (area.last.column - area.first.column + 1);
    if (cells > 100'000) {
        selectionSummary_->setText(tr("Selection too large to summarise"));
        return;
    }
    const auto views = book->range(currentSheet_, area);
    if (!views) return;
    double sum = 0;
    std::size_t numbers = 0;
    std::size_t filled = 0;
    for (const CellView& view : views.value()) {
        if (view.kind == CellKind::Empty) continue;
        ++filled;
        if (view.kind == CellKind::Number) {
            sum += view.number;
            ++numbers;
        }
    }
    const double average = numbers ? sum / static_cast<double>(numbers) : 0.0;
    selectionSummary_->setText(tr("Sum: %1   Average: %2   Count: %3")
                                   .arg(QString::number(sum, 'g', 15), QString::number(average, 'g', 15),
                                        QString::number(filled)));
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!confirmDiscardChanges()) {
        event->ignore();
        return;
    }
    // Everything is saved or discarded, so the recovery copy is no longer needed.
    session_->discardRecoveryCopy();
    event->accept();
}

bool MainWindow::confirmDiscardChanges() {
    if (grid_->isEditing() && !grid_->commitEdit()) return false;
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
    updateFormulaBar();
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
            if (info.hidden) continue;  // hidden sheets are listed under Sheet > Show Sheet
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

// The formula bar shows what the cell holds, unless the cell is being edited (then the editor's text is shown).
void MainWindow::updateFormulaBar() {
    updateColourSwatches();
    const CellAddress at = grid_->currentCell();
    const RangeAddress area = grid_->selection();
    QString name = QString::fromStdString(toA1(area.first));
    if (area.first != area.last) name += ":" + QString::fromStdString(toA1(area.last));
    nameBox_->setText(name);

    if (grid_->isEditing()) return;
    QString text;
    if (session_->workbook()) {
        if (const auto cell = session_->workbook()->cell(currentSheet_, at)) {
            text = QString::fromUtf8(cell.value().input.data(), static_cast<qsizetype>(cell.value().input.size()));
        }
    }
    formulaBar_->blockSignals(true);
    formulaBar_->setText(text);
    formulaBar_->blockSignals(false);
}

void MainWindow::updateStatus() {
    updateSelectionSummary();
    const CellAddress at = grid_->currentCell();
    QString text = QString::fromStdString(toA1(at));
    if (session_->workbook()) {
        if (const auto cell = session_->workbook()->cell(currentSheet_, at); cell && !cell.value().formula.empty()) {
            text += QStringLiteral("   ") + QString::fromStdString(cell.value().formula);
        }
    }
    status_->setText(text);
}

void MainWindow::reportError(const QString& action, const EngineError& error) {
    QMessageBox::warning(this, tr("Tableur"), tr("%1 failed.\n\n%2").arg(action, describe(error)));
}

}  // namespace tableur::ui
