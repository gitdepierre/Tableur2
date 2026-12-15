// Editing, selection, the formula bar and the clipboard on the real engine, offscreen (FR-E05).
#include "ui/main_window.h"

#include <gtest/gtest.h>

#include <QApplication>
#include <QClipboard>
#include <QLineEdit>
#include <QTest>

#include "ui/document_session.h"
#include "ui/grid/grid_view.h"

namespace tableur::ui {
namespace {

// A window that records failures instead of showing a dialog, which would block the test.
class SilentWindow : public MainWindow {
public:
    int failures = 0;

protected:
    void reportError(const QString&, const EngineError&) override { ++failures; }
};

// The window with its grid focused and the cell at A1 active.
class EditingWindow : public ::testing::Test {
protected:
    void SetUp() override {
        window = std::make_unique<SilentWindow>();
        window->show();
        grid = window->grid();
        book = window->session()->workbook();
        sheet = book->sheets().front().id;
        grid->setCurrentCell(CellAddress{0, 0});
    }
    std::string textAt(std::uint32_t row, std::uint16_t column) const {
        return grid->cellText(CellAddress{row, column});
    }

    std::unique_ptr<SilentWindow> window;
    GridView* grid = nullptr;
    Workbook* book = nullptr;
    SheetId sheet;
};

TEST_F(EditingWindow, TypingStartsAnEditAndEnterCommitsAndMovesDown) {
    QTest::keyClicks(grid, "42");
    EXPECT_TRUE(grid->isEditing());
    QTest::keyClick(grid, Qt::Key_Return);
    EXPECT_FALSE(grid->isEditing());
    EXPECT_EQ(textAt(0, 0), "42");
    EXPECT_EQ(grid->currentCell(), (CellAddress{1, 0}));
}

TEST_F(EditingWindow, EscapeCancelsTheEdit) {
    QTest::keyClicks(grid, "7");
    QTest::keyClick(grid, Qt::Key_Escape);
    EXPECT_FALSE(grid->isEditing());
    EXPECT_EQ(textAt(0, 0), "");
}

TEST_F(EditingWindow, TabCommitsAndMovesRight) {
    QTest::keyClicks(grid, "x");
    QTest::keyClick(grid, Qt::Key_Tab);
    EXPECT_EQ(textAt(0, 0), "x");
    EXPECT_EQ(grid->currentCell(), (CellAddress{0, 1}));
}

TEST_F(EditingWindow, ARefusedFormulaKeepsTheEditOpen) {
    QTest::keyClicks(grid, "=1+");
    QTest::keyClick(grid, Qt::Key_Return);
    EXPECT_EQ(window->failures, 1);
    EXPECT_TRUE(grid->isEditing());
    EXPECT_EQ(textAt(0, 0), "");
}

TEST_F(EditingWindow, F2EditsTheExistingInput) {
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "=2*3").ok());
    QTest::keyClick(grid, Qt::Key_F2);
    EXPECT_TRUE(grid->isEditing());
    EXPECT_EQ(grid->editText(), "=2*3");  // the formula, not its value
    grid->cancelEdit();
}

TEST_F(EditingWindow, FormulaBarEditsTheCell) {
    QLineEdit* bar = window->formulaBar();
    QTest::keyClicks(bar, "=1+2");
    EXPECT_TRUE(grid->isEditing());
    QTest::keyClick(bar, Qt::Key_Return);
    EXPECT_FALSE(grid->isEditing());
    EXPECT_EQ(textAt(0, 0), "3");
}

TEST_F(EditingWindow, ShiftArrowsSelectARange) {
    QTest::keyClick(grid, Qt::Key_Right, Qt::ShiftModifier);
    QTest::keyClick(grid, Qt::Key_Down, Qt::ShiftModifier);
    const RangeAddress selected = grid->selection();
    EXPECT_EQ(selected.first, (CellAddress{0, 0}));
    EXPECT_EQ(selected.last, (CellAddress{1, 1}));
    QTest::keyClick(grid, Qt::Key_Left);  // a plain arrow selects one cell again
    EXPECT_EQ(grid->selection().first, grid->selection().last);
}

TEST_F(EditingWindow, DeleteClearsTheSelection) {
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "keep?").ok());
    QTest::keyClick(grid, Qt::Key_Delete);
    EXPECT_EQ(textAt(0, 0), "");
}

TEST_F(EditingWindow, CopyAndPasteKeepFormulasAndShiftThem) {
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "5").ok());
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 1}, "=A1*2").ok());
    grid->setCurrentCell(CellAddress{0, 1});
    grid->copySelection();

    grid->setCurrentCell(CellAddress{3, 1});
    grid->pasteAtCursor();
    EXPECT_EQ(book->cell(sheet, CellAddress{3, 1}).value().formula, "=A4*2");
}

TEST_F(EditingWindow, PasteOfSystemTextReadsRowsAndColumns) {
    QApplication::clipboard()->setText("a\tb\nc\td");
    grid->setCurrentCell(CellAddress{5, 5});
    grid->pasteAtCursor();
    EXPECT_EQ(textAt(5, 5), "a");
    EXPECT_EQ(textAt(6, 6), "d");
}

TEST_F(EditingWindow, CutRemovesTheCellContent) {
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "move me").ok());
    grid->cutSelection();
    EXPECT_EQ(textAt(0, 0), "");
    EXPECT_EQ(QApplication::clipboard()->text(), "move me\n");
}

TEST_F(EditingWindow, FormulaBarShowsTheInputOfTheActiveCell) {
    ASSERT_TRUE(book->setCell(sheet, CellAddress{2, 2}, "=1+1").ok());
    grid->setCurrentCell(CellAddress{2, 2});
    EXPECT_EQ(window->formulaBar()->text(), "=1+1");
}

}  // namespace
}  // namespace tableur::ui
