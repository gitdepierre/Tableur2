// The window on the real engine, offscreen: sheet tabs, grid text, status line, undo and keyboard moves.
#include "ui/main_window.h"

#include <gtest/gtest.h>

#include <QLabel>
#include <QPixmap>
#include <QTabBar>
#include <QTest>

#include "ui/document_session.h"
#include "ui/grid/grid_view.h"

namespace tableur::ui {
namespace {

TEST(MainWindow, StartsWithOneSheetTabAndTheGridOnIt) {
    MainWindow window;
    ASSERT_NE(window.session()->workbook(), nullptr);
    EXPECT_EQ(window.sheetTabs()->count(), 1);
    EXPECT_EQ(window.sheetTabs()->tabText(0), "Sheet1");
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{0, 0}));
}

TEST(MainWindow, GridShowsTheEngineText) {
    MainWindow window;
    Workbook* book = window.session()->workbook();
    const SheetId sheet = book->sheets().front().id;
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "=1+2").ok());
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 1}, "Total").ok());
    EXPECT_EQ(window.grid()->cellText(CellAddress{0, 0}), "3");
    EXPECT_EQ(window.grid()->cellText(CellAddress{0, 1}), "Total");
}

TEST(MainWindow, StatusLineShowsTheCurrentCellAndItsFormula) {
    MainWindow window;
    Workbook* book = window.session()->workbook();
    const SheetId sheet = book->sheets().front().id;
    ASSERT_TRUE(book->setCell(sheet, CellAddress{1, 2}, "=2*5").ok());
    window.grid()->setCurrentCell(CellAddress{1, 2});
    auto* status = window.findChild<QLabel*>("cellStatus");
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text(), "C2   =2*5");
}

TEST(MainWindow, ArrowKeysMoveTheCurrentCell) {
    MainWindow window;
    window.show();
    QTest::keyClick(window.grid(), Qt::Key_Right);
    QTest::keyClick(window.grid(), Qt::Key_Down);
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{1, 1}));
    QTest::keyClick(window.grid(), Qt::Key_Left);
    QTest::keyClick(window.grid(), Qt::Key_Left);  // stays at column A
    EXPECT_EQ(window.grid()->currentCell(), (CellAddress{1, 0}));
}

TEST(MainWindow, UndoRevertsTheGridAndTheCommand) {
    MainWindow window;
    Workbook* book = window.session()->workbook();
    const SheetId sheet = book->sheets().front().id;
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "1").ok());
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "2").ok());
    EXPECT_EQ(window.grid()->cellText(CellAddress{0, 0}), "2");

    window.undo();
    EXPECT_EQ(window.grid()->cellText(CellAddress{0, 0}), "1");
    EXPECT_TRUE(book->canRedo());
}

TEST(MainWindow, RendersWithoutErrors) {
    MainWindow window;
    window.resize(800, 500);
    window.show();
    const QPixmap picture = window.grid()->grab();
    EXPECT_FALSE(picture.isNull());
    EXPECT_EQ(picture.size(), window.grid()->size());
}

}  // namespace
}  // namespace tableur::ui
