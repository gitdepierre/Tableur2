// The key user flows of the PRD (section 9), run on the real window offscreen. File choosers and the CSV options
// dialog cannot run in a test, so the flows that use them call the same engine commands the dialogs call.
// Set TABLEUR_SHOT_DIR to also save a screenshot of each flow's end state.
#include "ui/main_window.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include <QAction>
#include <QApplication>
#include <QMenuBar>
#include <QTest>

#include "ui/document_session.h"
#include "ui/grid/grid_view.h"

namespace tableur::ui {
namespace {

namespace fs = std::filesystem;

class Folder {
public:
    Folder() {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() / ("tableur-flows-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
        fs::create_directories(path_);
    }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    QString file(const std::string& name) const { return QString::fromStdString((path_ / name).string()); }

private:
    fs::path path_;
};

// Saves a screenshot of the window when TABLEUR_SHOT_DIR is set.
void screenshot(MainWindow& window, const std::string& name) {
    const char* dir = std::getenv("TABLEUR_SHOT_DIR");
    if (!dir) return;
    window.resize(1000, 640);
    window.show();
    QApplication::processEvents();
    window.grab().save(QString::fromUtf8(dir) + "/" + QString::fromStdString(name) + ".png");
}

// The menu command with this text (for example "&Undo") in the window's menus.
QAction* menuCommand(MainWindow& window, const QString& text) {
    for (QAction* top : window.menuBar()->actions()) {
        if (!top->menu()) continue;
        for (QAction* action : top->menu()->actions()) {
            if (action->text() == text) return action;
        }
    }
    return nullptr;
}

// Types a value into a cell of the grid, the way a user does.
void type(MainWindow& window, CellAddress at, const QString& text) {
    window.grid()->setCurrentCell(at);
    QTest::keyClicks(window.grid(), text);
    QTest::keyClick(window.grid(), Qt::Key_Return);
}

TEST(MvpFlows, CreateABudgetWithAFormulaThatUpdates) {
    // Flow 1: a blank Sheet1, labels and numbers typed, =SUM over the numbers, the total updates, save as ODS.
    Folder folder;
    MainWindow window;
    type(window, CellAddress{0, 0}, "Item");
    type(window, CellAddress{0, 1}, "Cost");
    type(window, CellAddress{1, 0}, "Rent");
    type(window, CellAddress{1, 1}, "1200");
    type(window, CellAddress{2, 0}, "Food");
    type(window, CellAddress{2, 1}, "300");
    type(window, CellAddress{3, 0}, "Total");
    type(window, CellAddress{3, 1}, "=SUM(B2:B3)");
    EXPECT_EQ(window.grid()->cellText(CellAddress{3, 1}), "1500");

    type(window, CellAddress{1, 1}, "1000");  // the total follows the change
    EXPECT_EQ(window.grid()->cellText(CellAddress{3, 1}), "1300");

    ASSERT_TRUE(window.session()->saveAs(folder.file("budget")).ok());
    EXPECT_EQ(window.session()->path(), folder.file("budget.ods"));
    EXPECT_FALSE(window.session()->hasUnsavedChanges());
    screenshot(window, "flow1_budget");
}

TEST(MvpFlows, ImportCsvCreatesASheetWithTheData) {
    // Flow 3: import a CSV file into a new sheet. The dialog chooses the separator; the engine call is the same.
    Folder folder;
    {
        std::ofstream out(folder.file("sales.csv").toStdString());
        out << "Region;Amount\nNorth;1200,5\nSouth;980\n";
    }
    MainWindow window;
    CsvOptions options;
    options.separator = ';';
    options.decimalMark = ',';
    const SheetId imported = window.session()->workbook()->importCsv(
        std::filesystem::path(folder.file("sales.csv").toStdString()), options).value();
    EXPECT_EQ(window.session()->workbook()->sheets().back().name, "sales");
    EXPECT_EQ(window.session()->workbook()->cell(imported, CellAddress{1, 1}).value().number, 1200.5);
}

TEST(MvpFlows, FormatAHeaderThenUndo) {
    // Flow 4: select A1:D1, bold, background colour, and the header is styled. Flow 5 undoes the format.
    MainWindow window;
    Workbook* book = window.session()->workbook();
    const SheetId sheet = book->sheets().front().id;
    for (std::uint16_t column = 0; column < 4; ++column) {
        ASSERT_TRUE(book->setCell(sheet, CellAddress{0, column}, "H" + std::to_string(column)).ok());
    }
    window.grid()->setCurrentCell(CellAddress{0, 0});
    QTest::keyClick(window.grid(), Qt::Key_Right, Qt::ShiftModifier);
    QTest::keyClick(window.grid(), Qt::Key_Right, Qt::ShiftModifier);
    QTest::keyClick(window.grid(), Qt::Key_Right, Qt::ShiftModifier);
    ASSERT_EQ(window.grid()->selection().last, (CellAddress{0, 3}));

    StylePatch header;
    header.bold = true;
    header.underline = true;
    header.fillColor = 0xDDEEFF;
    header.fontSize = 14;
    header.borders = Borders{true, true, true, true};
    window.setColumnWidthForSelection(140);
    ASSERT_TRUE(book->formatRange(sheet, window.grid()->selection(), header).ok());
    for (std::uint16_t column = 0; column < 4; ++column) {
        const CellStyle style = book->style(book->cell(sheet, CellAddress{0, column}).value().style);
        EXPECT_TRUE(style.bold);
        EXPECT_EQ(style.fillColor, std::optional<std::uint32_t>(0xDDEEFF));
    }
    screenshot(window, "flow4_header");

    menuCommand(window, "&Undo")->trigger();
    EXPECT_FALSE(book->style(book->cell(sheet, CellAddress{0, 0}).value().style).bold);
}

TEST(MvpFlows, UndoRevertsAnEditAndItsDependents) {
    // Flow 5: edit a value, undo, and the previous value returns with the formulas that use it.
    MainWindow window;
    Workbook* book = window.session()->workbook();
    const SheetId sheet = book->sheets().front().id;
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 0}, "10").ok());
    ASSERT_TRUE(book->setCell(sheet, CellAddress{0, 1}, "=A1*2").ok());
    type(window, CellAddress{0, 0}, "50");
    EXPECT_EQ(window.grid()->cellText(CellAddress{0, 1}), "100");

    QAction* undo = menuCommand(window, "&Undo");
    ASSERT_NE(undo, nullptr);
    EXPECT_TRUE(undo->isEnabled());
    undo->trigger();  // Edit > Undo
    EXPECT_EQ(window.grid()->cellText(CellAddress{0, 0}), "10");
    EXPECT_EQ(window.grid()->cellText(CellAddress{0, 1}), "20");
}

TEST(MvpFlows, RecoveryCopyIsWrittenForUnsavedWork) {
    // Flow 6: unsaved work is written to a recovery copy, which the next start offers. The autosave timer does
    // the same write every minute; here it is called directly.
    Folder folder;
    MainWindow window;
    window.session()->setRecoveryFolder(folder.file(""));
    type(window, CellAddress{0, 0}, "unsaved");
    ASSERT_TRUE(window.session()->writeRecoveryCopy().ok());
    EXPECT_EQ(window.session()->recoveryFiles().size(), 1);
    screenshot(window, "flow6_unsaved");
}

}  // namespace
}  // namespace tableur::ui
