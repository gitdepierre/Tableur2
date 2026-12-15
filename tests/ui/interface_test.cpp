// Toolbar, View, Window and Sheet commands (PRD section 5.6 and FR-W01). Tests use the real window offscreen and
// a window whose error dialogs do not open, so no test waits for a modal dialog.
#include "ui/main_window.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QStatusBar>
#include <QTest>
#include <QScrollBar>
#include <QTabBar>
#include <QToolBar>

#include "ui/document_session.h"
#include "ui/grid/grid_geometry.h"
#include "ui/grid/grid_view.h"

namespace tableur::ui {
namespace {

class QuietWindow : public MainWindow {
public:
    int failures = 0;

    // The colour at the swatch's centre for a toolbar colour action.
    QColor toolbarIconPixel(QAction* action) const { return action->icon().pixmap(16, 16).toImage().pixelColor(8, 13); }

    // The number of visible sheet tabs.
    int sheetTabCount() const { return findChild<QTabBar*>("sheetTabs")->count(); }

protected:
    void reportError(const QString&, const EngineError&) override { ++failures; }
};

QAction* findAction(QWidget* root, const QString& text) {
    for (QAction* action : root->findChildren<QAction*>()) {
        if (action->text() == text) return action;
    }
    return nullptr;
}

QAction* menuItem(MainWindow& window, const QString& menuTitle, const QString& text) {
    for (QAction* top : window.menuBar()->actions()) {
        if (top->text() != menuTitle || !top->menu()) continue;
        for (QAction* action : top->menu()->actions()) {
            if (action->text() == text) return action;
        }
    }
    return nullptr;
}

QAction* toolbarButton(MainWindow& window, const QString& label) {
    for (QAction* action : window.findChild<QToolBar*>("mainToolBar")->actions()) {
        if (action->iconText() == label) return action;
    }
    return nullptr;
}

TEST(Toolbar, ButtonsAreTheSameActionsAsTheMenuItems) {
    QuietWindow window;
    QToolBar* bar = window.findChild<QToolBar*>("mainToolBar");
    ASSERT_NE(bar, nullptr);
    QAction* bold = toolbarButton(window, "B");
    ASSERT_NE(bold, nullptr);
    EXPECT_EQ(bold, menuItem(window, "F&ormat", "&Bold"));  // one action, so both stay in step
    EXPECT_FALSE(bold->toolTip().isEmpty());
}

TEST(Toolbar, BoldButtonFormatsTheActiveCell) {
    QuietWindow window;
    window.grid()->setCurrentCell(CellAddress{0, 0});
    toolbarButton(window, "B")->trigger();
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    EXPECT_TRUE(window.session()->workbook()->style(
        window.session()->workbook()->cell(sheet, CellAddress{0, 0}).value().style).bold);
}

TEST(Toolbar, TooltipNamesTheShortcut) {
    QuietWindow window;
    QAction* save = menuItem(window, "&File", "&Save");
    ASSERT_NE(save, nullptr);
    EXPECT_TRUE(save->toolTip().startsWith("Save"));
    EXPECT_NE(save->toolTip().indexOf('('), -1);  // the shortcut, in brackets
}

TEST(View, FormulaBarAndStatusBarCanBeHidden) {
    QuietWindow window;
    window.show();
    QAction* formula = menuItem(window, "&View", "&Formula Bar");
    ASSERT_NE(formula, nullptr);
    EXPECT_TRUE(formula->isChecked());
    formula->trigger();
    EXPECT_FALSE(window.formulaBar()->isVisibleTo(&window));
    formula->trigger();
    EXPECT_TRUE(window.formulaBar()->isVisibleTo(&window));

    QAction* status = menuItem(window, "&View", "&Status Bar");
    ASSERT_NE(status, nullptr);
    status->trigger();
    EXPECT_FALSE(window.statusBar()->isVisibleTo(&window));
}

TEST(View, ToolbarCanBeHidden) {
    QuietWindow window;
    window.show();
    QToolBar* bar = window.findChild<QToolBar*>("mainToolBar");
    QAction* toggle = bar->toggleViewAction();
    toggle->trigger();
    EXPECT_FALSE(bar->isVisibleTo(&window));
}

TEST(Edit, SelectAllSelectsTheWholeSheetAndKeepsTheActiveCell) {
    QuietWindow window;
    window.grid()->setCurrentCell(CellAddress{2, 3});
    menuItem(window, "&Edit", "Select &All")->trigger();
    const RangeAddress area = window.grid()->selection();
    EXPECT_EQ(area.first, (CellAddress{0, 0}));
    EXPECT_EQ(area.last, (CellAddress{kMaxRows - 1, kMaxColumns - 1}));
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{0, 0}));
}

TEST(Sheets, AddSheetShowsTheNewSheetWithAFreeName) {
    QuietWindow window;
    window.addSheet();
    ASSERT_EQ(window.sheetTabs()->count(), 2);
    EXPECT_EQ(window.sheetTabs()->tabText(window.sheetTabs()->currentIndex()), "Sheet2");
    window.addSheet();
    EXPECT_EQ(window.sheetTabs()->tabText(window.sheetTabs()->currentIndex()), "Sheet3");
    EXPECT_EQ(window.failures, 0);
}

TEST(Sheets, RenameChangesTheTabName) {
    QuietWindow window;
    window.renameCurrentSheet("Budget");
    EXPECT_EQ(window.sheetTabs()->tabText(0), "Budget");
    EXPECT_EQ(window.failures, 0);
}

TEST(Sheets, RenameRejectsADuplicateName) {
    QuietWindow window;
    window.addSheet();  // Sheet2
    window.renameCurrentSheet("Sheet1");
    EXPECT_EQ(window.failures, 1);
    EXPECT_EQ(window.sheetTabs()->tabText(window.sheetTabs()->currentIndex()), "Sheet2");
}

TEST(Sheets, DeleteRemovesTheCurrentSheet) {
    QuietWindow window;
    window.addSheet();
    window.deleteCurrentSheet();
    EXPECT_EQ(window.sheetTabs()->count(), 1);
    EXPECT_EQ(window.failures, 0);
}

TEST(Sheets, TheLastSheetCannotBeDeleted) {
    QuietWindow window;
    window.deleteCurrentSheet();
    EXPECT_EQ(window.sheetTabs()->count(), 1);
    EXPECT_EQ(window.failures, 1);
}

TEST(Sheets, UndoRemovesAnAddedSheet) {
    QuietWindow window;
    window.addSheet();
    ASSERT_EQ(window.sheetTabs()->count(), 2);
    menuItem(window, "&Edit", "&Undo")->trigger();
    EXPECT_EQ(window.sheetTabs()->count(), 1);
}

TEST(Rows, InsertAboveTheSelectionMovesCellsDown) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "x").ok());
    window.grid()->setCurrentCell(CellAddress{0, 0});
    menuItem(window, "&Insert", "Insert &Rows Above")->trigger();
    EXPECT_EQ(window.session()->workbook()->cell(sheet, CellAddress{1, 0}).value().text, "x");
    EXPECT_EQ(window.failures, 0);
}

TEST(Rows, DeleteRemovesTheSelectedRow) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "gone").ok());
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{1, 0}, "kept").ok());
    window.grid()->setCurrentCell(CellAddress{0, 0});
    menuItem(window, "&Insert", "Delete &Rows")->trigger();
    EXPECT_EQ(window.session()->workbook()->cell(sheet, CellAddress{0, 0}).value().text, "kept");
}

TEST(GoTo, SelectsACellOrARange) {
    QuietWindow window;
    window.goToCell("C5");
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{4, 2}));
    window.goToCell("A1:B2");
    EXPECT_EQ(window.grid()->selection().last, (CellAddress{1, 1}));
    EXPECT_EQ(window.failures, 0);
    window.goToCell("not a cell");
    EXPECT_EQ(window.failures, 1);
}

TEST(Status, SummarisesTheSelection) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "1").ok());
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 1}, "2").ok());
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 2}, "abc").ok());
    window.goToCell("A1:C1");
    const auto* summary = window.findChild<QLabel*>("selectionSummary");
    ASSERT_NE(summary, nullptr);
    EXPECT_EQ(summary->text(), "Sum: 3   Average: 1.5   Count: 3");
}

TEST(Find, FindsTheNextCellAndWraps) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{2, 0}, "target").ok());
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{5, 1}, "target too").ok());
    window.grid()->setCurrentCell(CellAddress{0, 0});
    window.setFindTextForTest("TARGET");
    window.findNext();
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{2, 0}));
    window.findNext();
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{5, 1}));
    window.findNext();  // wraps to the first match
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{2, 0}));
    EXPECT_EQ(window.failures, 0);
}

TEST(View, GridlinesAndFormulasAreViewOptions) {
    QuietWindow window;
    QAction* gridlines = menuItem(window, "&View", "Show &Gridlines");
    QAction* formulas = menuItem(window, "&View", "Show &Formulas");
    ASSERT_NE(gridlines, nullptr);
    ASSERT_NE(formulas, nullptr);
    EXPECT_TRUE(gridlines->isChecked());
    EXPECT_FALSE(formulas->isChecked());
    formulas->trigger();
    EXPECT_TRUE(formulas->isChecked());
    gridlines->trigger();
    EXPECT_FALSE(gridlines->isChecked());
}

TEST(Fill, FillDownCopiesTheTopRowWithRelativeReferences) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "2").ok());
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 1}, "=A1*10").ok());
    window.grid()->selectRange(RangeAddress{CellAddress{0, 0}, CellAddress{2, 1}});
    window.fillDown();
    EXPECT_EQ(window.session()->workbook()->cell(sheet, CellAddress{2, 1}).value().formula, "=A3*10");
    EXPECT_EQ(window.session()->workbook()->cell(sheet, CellAddress{2, 0}).value().text, "2");
}

TEST(Fill, ClearFormatsKeepsTheContents) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "kept").ok());
    StylePatch bold;
    bold.bold = true;
    ASSERT_TRUE(window.session()->workbook()->formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, bold).ok());
    window.grid()->setCurrentCell(CellAddress{0, 0});
    window.clearFormats();
    const auto cell = window.session()->workbook()->cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(cell.text, "kept");
    EXPECT_FALSE(window.session()->workbook()->style(cell.style).bold);
}

TEST(Format, UnderlineStrikeWrapAndFontApplyToTheSelection) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "text").ok());
    window.grid()->setCurrentCell(CellAddress{0, 0});
    menuItem(window, "F&ormat", "&Underline")->trigger();
    menuItem(window, "F&ormat", "&Strikethrough")->trigger();
    menuItem(window, "F&ormat", "&Wrap Text")->trigger();
    window.setFontFamily("Georgia");
    window.setFontSize(18);
    const CellStyle style = window.session()->workbook()->style(
        window.session()->workbook()->cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_TRUE(style.underline);
    EXPECT_TRUE(style.strikethrough);
    EXPECT_TRUE(style.wrap);
    EXPECT_EQ(style.fontFamily, "Georgia");
    EXPECT_EQ(style.fontSize, 18);
    EXPECT_EQ(window.failures, 0);
}

TEST(Sizes, ColumnWidthAndRowHeightApplyToTheSelectionAndAreUndoable) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    window.grid()->selectRange(RangeAddress{CellAddress{0, 0}, CellAddress{1, 1}});
    window.setColumnWidthForSelection(150);
    window.setRowHeightForSelection(40);
    EXPECT_EQ(window.session()->workbook()->columnWidths(sheet).value().size(), 2u);
    EXPECT_EQ(window.session()->workbook()->rowHeights(sheet).value().size(), 2u);
    // The grid lays out the new sizes.
    EXPECT_EQ(window.grid()->columnPixelWidth(1), 150);
    // Each row is its own undo step, so the two rows take two undos.
    menuItem(window, "&Edit", "&Undo")->trigger();
    menuItem(window, "&Edit", "&Undo")->trigger();
    EXPECT_EQ(window.session()->workbook()->rowHeights(sheet).value().size(), 0u);
    EXPECT_EQ(window.failures, 0);
}

TEST(Layout, BordersApplyToTheSelection) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    window.grid()->selectRange(RangeAddress{CellAddress{0, 0}, CellAddress{1, 1}});
    for (QAction* action : menuItem(window, "F&ormat", "&Borders")->menu()->actions()) {
        if (action->text() == "&All Borders") action->trigger();
    }
    const CellStyle style = window.session()->workbook()->style(
        window.session()->workbook()->cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.borders, (Borders{true, true, true, true}));
    EXPECT_EQ(window.failures, 0);
}

TEST(Layout, HiddenRowsAreSkippedByTheCursorAndCanBeShown) {
    QuietWindow window;
    window.grid()->setCurrentCell(CellAddress{0, 0});
    window.grid()->selectRange(RangeAddress{CellAddress{1, 0}, CellAddress{1, 0}});
    window.setRowsHiddenInSelection(true);
    window.grid()->setCurrentCell(CellAddress{0, 0});
    QTest::keyClick(window.grid(), Qt::Key_Down);
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{2, 0}));
    window.grid()->selectRange(RangeAddress{CellAddress{0, 0}, CellAddress{5, 0}});
    window.setRowsHiddenInSelection(false);
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    EXPECT_TRUE(window.session()->workbook()->hiddenRows(sheet).value().empty());
}

TEST(Layout, DraggingAColumnEdgeResizesTheColumn) {
    QuietWindow window;
    window.show();
    window.grid()->setCurrentCell(CellAddress{0, 0});
    // Column B's right edge in the header: header height is 24, so press at y = 10.
    const int edge = GridGeometry::kHeaderWidth + GridGeometry::kCellWidth * 2 - window.grid()->horizontalScrollBar()->value();
    QTest::mousePress(window.grid()->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(edge, 10));
    QTest::mouseMove(window.grid()->viewport(), QPoint(edge + 40, 10));
    QTest::mouseRelease(window.grid()->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(edge + 40, 10));
    EXPECT_EQ(window.grid()->columnPixelWidth(1), GridGeometry::kCellWidth + 40);
    EXPECT_EQ(window.failures, 0);
}

TEST(Layout, DoubleClickingAColumnEdgeFitsTheColumnToItsText) {
    QuietWindow window;
    window.show();
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 1}, "a much longer piece of text than the default").ok());
    const int edge = GridGeometry::kHeaderWidth + GridGeometry::kCellWidth * 2 - window.grid()->horizontalScrollBar()->value();
    QTest::mouseDClick(window.grid()->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(edge, 10));
    EXPECT_GT(window.grid()->columnPixelWidth(1), GridGeometry::kCellWidth);
    EXPECT_EQ(window.failures, 0);
}

TEST(View, ZoomScalesTheGridAndTheStatusBarShowsIt) {
    QuietWindow window;
    window.show();
    window.grid()->setZoom(2.0);
    EXPECT_EQ(window.findChild<QLabel*>("zoomLevel")->text(), "200%");
    const int size = window.grid()->columnPixelWidth(1);
    EXPECT_EQ(size, GridGeometry::kCellWidth);  // grid units do not change with zoom
    window.grid()->setZoom(0.0);                 // clamped to the minimum
    EXPECT_DOUBLE_EQ(window.grid()->zoom(), GridView::kMinZoom);
    menuItem(window, "&View", "&Actual Size")->trigger();
    EXPECT_DOUBLE_EQ(window.grid()->zoom(), 1.0);
    EXPECT_EQ(window.failures, 0);
}

TEST(Sheets, DuplicateMoveHideAndShowFromTheSheetMenu) {
    QuietWindow window;
    const auto* book = window.session()->workbook();
    menuItem(window, "&Sheet", "&Duplicate Sheet")->trigger();
    EXPECT_EQ(window.sheetTabCount(), 2);
    EXPECT_EQ(book->sheets().size(), 2u);
    menuItem(window, "&Sheet", "Move &Left")->trigger();
    EXPECT_EQ(book->sheets().front().name, "Sheet1 (2)");
    menuItem(window, "&Sheet", "&Hide Sheet")->trigger();
    EXPECT_EQ(window.sheetTabCount(), 1);
    EXPECT_TRUE(book->sheets()[0].hidden);  // the copy, which was moved to the front
    EXPECT_EQ(window.failures, 0);
}

TEST(File, PreferencesAreInTheFileMenuAndBackupCountIsClamped) {
    QuietWindow window;
    EXPECT_NE(menuItem(window, "&File", "&Preferences..."), nullptr);
    DocumentSession session;
    session.setBackupsKept(0);
    EXPECT_EQ(session.backupsKept(), 1);
    session.setBackupsKept(500);
    EXPECT_EQ(session.backupsKept(), 50);
    EXPECT_EQ(window.failures, 0);
}

TEST(File, DocumentPropertiesAreInTheFileMenu) {
    QuietWindow window;
    EXPECT_NE(menuItem(window, "&File", "Document &Properties..."), nullptr);
    EXPECT_EQ(window.failures, 0);
}

TEST(File, ExportAndPrintAreInTheFileMenu) {
    QuietWindow window;
    EXPECT_NE(menuItem(window, "&File", "Export &Markdown..."), nullptr);
    EXPECT_NE(menuItem(window, "&File", "Export &HTML..."), nullptr);
    EXPECT_NE(menuItem(window, "&File", "Export &PDF..."), nullptr);
    EXPECT_NE(menuItem(window, "&File", "Export &Flat ODS..."), nullptr);
    EXPECT_NE(menuItem(window, "&File", "&Print..."), nullptr);
    EXPECT_NE(menuItem(window, "&File", "Page Set&up..."), nullptr);
    EXPECT_EQ(window.failures, 0);
}

TEST(Edit, PasteSpecialSubmenuIsInTheEditMenu) {
    QuietWindow window;
    EXPECT_NE(menuItem(window, "&Edit", "Paste &Special"), nullptr);
    EXPECT_NE(findAction(&window, "Find and &Replace..."), nullptr);
    EXPECT_EQ(window.failures, 0);
}

TEST(View, HidingHeadersGivesTheGridTheWholeWindow) {
    QuietWindow window;
    window.show();
    const int withHeaders = window.grid()->headerWidth();
    EXPECT_EQ(withHeaders, GridGeometry::kHeaderWidth);
    menuItem(window, "&View", "Show &Headers")->trigger();
    EXPECT_FALSE(window.grid()->showHeaders());
    EXPECT_EQ(window.grid()->headerWidth(), 0);
    EXPECT_EQ(window.grid()->headerHeight(), 0);
    menuItem(window, "&View", "Show &Headers")->trigger();
    EXPECT_EQ(window.grid()->headerWidth(), GridGeometry::kHeaderWidth);
    EXPECT_EQ(window.failures, 0);
}

TEST(View, DarkAppearanceTogglesFromTheViewMenu) {
    QuietWindow window;
    EXPECT_FALSE(window.grid()->darkAppearance());
    menuItem(window, "&View", "&Dark Appearance")->trigger();
    EXPECT_TRUE(window.grid()->darkAppearance());
    EXPECT_EQ(window.failures, 0);
}

TEST(Colours, GridlineColourCanBeSetAndRestored) {
    QuietWindow window;
    const QColor defaultColour = window.grid()->gridlineColour();
    window.grid()->setGridlineColour(QColor(0x80, 0x00, 0x00));
    EXPECT_EQ(window.grid()->gridlineColour(), QColor(0x80, 0x00, 0x00));
    window.grid()->setGridlineColour(QColor());
    EXPECT_EQ(window.grid()->gridlineColour(), defaultColour);
}

TEST(Colours, AutomaticTextColourClearsTheExplicitColour) {
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    window.grid()->selectRange(RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}});
    menuItem(window, "F&ormat", "&Automatic Text Colour")->trigger();
    const CellStyle style = window.session()->workbook()->style(
        window.session()->workbook()->cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.textColor, 0u);
    EXPECT_EQ(window.failures, 0);
}

TEST(Colours, ToolbarSwatchesShowTheActiveCellColours) {
    QuietWindow window;
    window.show();
    Workbook* book = window.session()->workbook();
    const SheetId sheet = book->sheets().front().id;
    StylePatch patch;
    patch.fillColor = 0x336699;
    patch.textColor = 0xCC2200;
    ASSERT_TRUE(book->formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, patch).ok());
    window.grid()->setCurrentCell(CellAddress{0, 0});  // refreshes the swatches, as moving the cursor does
    QAction* fill = menuItem(window, "F&ormat", "&Background Colour...");
    QAction* textAction = menuItem(window, "F&ormat", "&Text Colour...");
    ASSERT_NE(fill, nullptr);
    ASSERT_NE(textAction, nullptr);
    EXPECT_EQ(window.toolbarIconPixel(textAction), QColor(0xCC, 0x22, 0x00));
    EXPECT_EQ(window.toolbarIconPixel(fill), QColor(0x33, 0x66, 0x99));
    EXPECT_EQ(window.failures, 0);
}

TEST(Window, MinimiseAndZoomAreInTheWindowMenu) {
    QuietWindow window;
    // The Window menu is built when it opens, so open it first.
    for (QAction* top : window.menuBar()->actions()) {
        if (top->text() == "&Window") QMetaObject::invokeMethod(top->menu(), "aboutToShow");
    }
    EXPECT_NE(menuItem(window, "&Window", "&Minimise"), nullptr);
    EXPECT_NE(menuItem(window, "&Window", "&Zoom"), nullptr);
}

}  // namespace
}  // namespace tableur::ui
