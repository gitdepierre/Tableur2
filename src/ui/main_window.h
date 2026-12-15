#pragma once

#include <QMainWindow>

#include "tableur/engine/result.h"
#include "tableur/engine/workbook.h"

class QAction;
class QLabel;
class QLineEdit;
class QTabBar;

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
    void newDocument();
    void openDocument();
    bool saveDocument();
    bool saveDocumentAs();
    void undo();
    void redo();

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
    void refreshSheets();
    void updateCommands();
    void updateStatus();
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
};

}  // namespace tableur::ui
