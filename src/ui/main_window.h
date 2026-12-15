#pragma once

#include <QMainWindow>

#include "tableur/engine/result.h"
#include "tableur/engine/workbook.h"

class QAction;
class QLabel;
class QTabBar;

namespace tableur::ui {

class DocumentSession;
class GridView;

// The application window: menus, sheet tabs, the grid, and the status line. It only calls the public
// engine API through DocumentSession and GridView.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    DocumentSession* session() const { return session_; }
    GridView* grid() const { return grid_; }
    QTabBar* sheetTabs() const { return tabs_; }

    // File and Edit commands. The save and replace commands return false when the user cancels.
    void newDocument();
    void openDocument();
    bool saveDocument();
    bool saveDocumentAs();
    void undo();
    void redo();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    // True when the window may replace or close its workbook: nothing is unsaved, or the user chose to
    // save or discard the changes.
    bool confirmDiscardChanges();
    void showSheet(SheetId sheet);
    void refreshSheets();
    void updateCommands();
    void updateStatus();
    void showError(const QString& action, const EngineError& error);

    DocumentSession* session_;
    GridView* grid_;
    QTabBar* tabs_;
    QLabel* status_;
    QAction* undoAction_;
    QAction* redoAction_;
    SheetId currentSheet_;
};

}  // namespace tableur::ui
