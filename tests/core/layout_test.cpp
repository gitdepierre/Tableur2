// Borders (FR-S01, FR-S04 in part) and hidden rows and columns (FR-E12): changes, undo and the ODS round trip.
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <unistd.h>

namespace tableur {
namespace {

namespace fs = std::filesystem;

TEST(Borders, PatchSetsTheEdges) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    StylePatch edges;
    edges.borders = Borders{false, true, false, false};  // bottom only
    ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, edges).ok());
    const CellStyle style = book.style(book.cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.borders, (Borders{false, true, false, false}));
}

TEST(Hidden, HideAndShowRowsAndColumns) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setRowHidden(sheet, 3, true).ok());
    ASSERT_TRUE(book.setColumnHidden(sheet, 1, true).ok());
    EXPECT_EQ(book.hiddenRows(sheet).value(), std::vector<std::uint32_t>{3});
    EXPECT_EQ(book.hiddenColumns(sheet).value(), std::vector<std::uint16_t>{1});
    ASSERT_TRUE(book.setRowHidden(sheet, 3, false).ok());
    EXPECT_TRUE(book.hiddenRows(sheet).value().empty());
}

TEST(Hidden, UndoRestoresVisibility) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setColumnHidden(sheet, 2, true).ok());
    ASSERT_TRUE(book.undo().ok());
    EXPECT_TRUE(book.hiddenColumns(sheet).value().empty());
}

TEST(Hidden, OutOfRangeIsRejected) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    EXPECT_EQ(book.setRowHidden(sheet, kMaxRows, true).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.setColumnHidden(sheet, kMaxColumns, true).error().code, EngineError::Code::OutOfRange);
}

TEST(Layout, BordersAndHiddenRowsSurviveASave) {
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-layout-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    {
        Workbook book = Workbook::create().value();
        const SheetId sheet = book.sheets().front().id;
        ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "boxed").ok());
        StylePatch box;
        box.borders = Borders{true, true, true, true};
        ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, box).ok());
        ASSERT_TRUE(book.setRowHidden(sheet, 5, true).ok());   // a hidden row with no cells
        ASSERT_TRUE(book.setColumnHidden(sheet, 2, true).ok());
        ASSERT_TRUE(book.save(folder / "layout.ods").ok());
    }
    Workbook reopened = Workbook::open(folder / "layout.ods").value();
    const SheetId sheet = reopened.sheets().front().id;
    const CellStyle style = reopened.style(reopened.cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.borders, (Borders{true, true, true, true}));
    EXPECT_EQ(reopened.hiddenRows(sheet).value(), std::vector<std::uint32_t>{5});
    EXPECT_EQ(reopened.hiddenColumns(sheet).value(), std::vector<std::uint16_t>{2});
    std::error_code ec;
    fs::remove_all(folder, ec);
}

}  // namespace
}  // namespace tableur
