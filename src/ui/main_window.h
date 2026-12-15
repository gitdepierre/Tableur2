#pragma once

#include <QMainWindow>

#include <QPrinter>
#include <QTextDocument>

#include "tableur/engine/result.h"
#include "tableur/engine/workbook.h"

class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QFontComboBox;
class QComboBox;
class QTabBar;
class QToolBar;
class QWidget;
class QTimer;

namespace tableur::ui {

class DocumentSession;
class GridView;

// The application window: menus, sheet tabs, the formula bar, the grid, and the status line. It calls the
// public engine API only, through DocumentSession and GridView.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    DocumentSession* session() const { return session_; }
    GridView* grid() const { return grid_; }
    QTabBar* sheetTabs() const { return tabs_; }
    QLineEdit* formulaBar() const { return formulaBar_; }

    // File and Edit commands. The save and replace commands return false when the user cancels.
    // Each document has its own window (FR-W03). New and Open use a new window, unless Open can reuse this
    // window because it is empty and unchanged.
    void newDocument();
    void openDocument();
    void openPath(const QString& file);
    bool saveDocument();
    bool saveDocumentAs();
    void saveCopyAs();
    void undo();
    void redo();
    // Starts autosave to recovery copies (FR-F11) and offers to recover left-over work. The application calls
    // it once the window is shown; tests do not, so they never write to the user's recovery folder.
    void startRecoveryService();
    // CSV and TSV (FR-F04, FR-F05). Export writes the current sheet.
    void importCsv();
    void exportCsv();
    // Formatting (FR-S01 to FR-S04) of the selection. Bold and italic toggle from the active cell.
    void formatSelection(const StylePatch& patch);
    void toggleBold();
    void toggleItalic();
    void chooseTextColour();
    void chooseFillColour();
    // Sheets (FR-W01): add, rename and delete the current sheet. Deletes are undoable, so there is no confirmation.
    void addSheet();
    void renameCurrentSheet(const QString& name);
    void deleteCurrentSheet();
    void duplicateCurrentSheet();
    void moveCurrentSheet(int step);
    void setCurrentSheetHidden(bool hidden);
    void chooseHiddenSheet();
    void renameCurrentSheetWithDialog();
    void findReplaceCommand();
    // Markdown, HTML and PDF export of the current sheet, and printing (FR-U02).
    void exportTextFile(const QString& title, const QString& filter, const QString& extension,
                        Workbook::ExportFormat format);
    QTextDocument* sheetDocument();
    void exportPdf();
    void printSheet();
    void pageSetup();
    void documentProperties();
    void preferences();
    void applyRecoverySettings();
    QPrinter printer_;
    // Replaces in every cell of the current sheet and reports the count in the status bar.
    void replaceEverywhere(const QString& search, const QString& replacement, FindOptions options);
    // Rows and columns (FR-E11): insert above, or insert left of, the selection; delete the selected rows or columns.
    void insertRowsAtSelection();
    void insertColumnsAtSelection();
    void deleteRowsAtSelection();
    void deleteColumnsAtSelection();
    // Find (FR-E08 in part): asks for the text, or finds the next match on the current sheet from the cursor.
    void findCommand();
    void findNext();
    // Fill (FR-E12 family): copies the top row down, or the left column right, into the selection. Each copied
    // row or column is its own undo step, because the engine records one paste per call.
    void fillDown();
    void fillRight();
    void clearFormats();
    void setFontFamily(const QString& family);
    void setFontSize(int points);
    // Column widths and row heights of the selected columns and rows (FR-S11). Each column or row is its own undo step.
    void setColumnWidthForSelection(std::uint32_t width);
    void setRowHeightForSelection(std::uint32_t height);
    void chooseColumnWidth();
    void chooseRowHeight();
    // Hides or shows the selected rows or columns (FR-E12). Each row or column is its own undo step, and a selection
    // larger than the limit is refused.
    void setRowsHiddenInSelection(bool hidden);
    void setColumnsHiddenInSelection(bool hidden);
    // Sets the text Find Next searches for, without asking (used by tests).
    void setFindTextForTest(const QString& text) { findText_ = text; }
    // Go to cell (FR-P06): selects a cell or range written in A1 notation.
    void goToCell(const QString& reference);

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

    // Tells the user that a command failed. Tests override it, because a dialog would block them.
    virtual void reportError(const QString& action, const EngineError& error);

private:
    // True when the window may replace or close its workbook: nothing is unsaved, or the user chose to
    // save or discard the changes.
    bool confirmDiscardChanges();
    void showSheet(SheetId sheet);
    CellStyle activeStyle() const;
    // Shows the text and fill colours of the active cell as bars under the toolbar's colour buttons.
    void updateColourSwatches();
    QAction* textColourAction_ = nullptr;
    QAction* fillColourAction_ = nullptr;
    void offerRecovery();
    void autosave();
    void refreshSheets();
    void updateCommands();
    void updateStatus();
    void updateSelectionSummary();
    bool isPristine() const;
    MainWindow* createWindow();
    void populateWindowMenu(QMenu* menu);
    void populateRecentMenu(QMenu* menu);
    void updateFormulaBar();

    DocumentSession* session_;
    GridView* grid_;
    QTabBar* tabs_;
    QLineEdit* formulaBar_;
    QLabel* nameBox_;
    QLabel* status_;
    QAction* undoAction_;
    QAction* redoAction_;
    SheetId currentSheet_;
    QTimer* autosave_;
    QToolBar* toolbar_ = nullptr;
    QWidget* formulaRow_ = nullptr;
    QAction* statusBarAction_ = nullptr;
    QLabel* selectionSummary_ = nullptr;
    QLabel* zoomLabel_ = nullptr;
    QString findText_;
    QFontComboBox* fontFamilyBox_ = nullptr;
    QComboBox* fontSizeBox_ = nullptr;
};

}  // namespace tableur::ui
