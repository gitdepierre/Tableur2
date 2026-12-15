// Column widths and row heights (FR-S11): limits, undo, and the ODS round trip.
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <unistd.h>

namespace tableur {
namespace {

namespace fs = std::filesystem;

TEST(Sizes, SetAndClearAColumnWidth) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setColumnWidth(sheet, 2, 150).ok());
    auto widths = book.columnWidths(sheet).value();
    ASSERT_EQ(widths.size(), 1u);
    EXPECT_EQ(widths[0], (AxisSize{2, 150}));
    ASSERT_TRUE(book.setColumnWidth(sheet, 2, 0).ok());  // zero restores the default
    EXPECT_TRUE(book.columnWidths(sheet).value().empty());
}

TEST(Sizes, DefaultValuesAreNotStored) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setRowHeight(sheet, 4, kDefaultRowHeight).ok());
    EXPECT_TRUE(book.rowHeights(sheet).value().empty());
}

TEST(Sizes, OutOfRangeIsRejected) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    EXPECT_EQ(book.setColumnWidth(sheet, 0, kMinColumnWidth - 1).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.setColumnWidth(sheet, 0, kMaxColumnWidth + 1).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.setRowHeight(sheet, 0, kMaxRowHeight + 1).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.setRowHeight(SheetId{99}, 0, 30).error().code, EngineError::Code::NoSuchSheet);
}

TEST(Sizes, UndoRestoresTheSize) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setRowHeight(sheet, 1, 40).ok());
    ASSERT_TRUE(book.undo().ok());
    EXPECT_TRUE(book.rowHeights(sheet).value().empty());
}

TEST(Sizes, SurviveASaveAndReopen) {
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-sizes-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    {
        Workbook book = Workbook::create().value();
        const SheetId sheet = book.sheets().front().id;
        ASSERT_TRUE(book.setColumnWidth(sheet, 0, 200).ok());
        ASSERT_TRUE(book.setColumnWidth(sheet, 3, 60).ok());
        ASSERT_TRUE(book.setRowHeight(sheet, 2, 48).ok());
        ASSERT_TRUE(book.setRowHeight(sheet, 900, 12).ok());  // a row with no cells keeps its height
        ASSERT_TRUE(book.save(folder / "sizes.ods").ok());
    }
    Workbook reopened = Workbook::open(folder / "sizes.ods").value();
    const SheetId sheet = reopened.sheets().front().id;
    const auto columns = reopened.columnWidths(sheet).value();
    ASSERT_EQ(columns.size(), 2u);
    EXPECT_EQ(columns[0], (AxisSize{0, 200}));
    EXPECT_EQ(columns[1], (AxisSize{3, 60}));
    const auto rows = reopened.rowHeights(sheet).value();
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0], (AxisSize{2, 48}));
    EXPECT_EQ(rows[1], (AxisSize{900, 12}));
    std::error_code ec;
    fs::remove_all(folder, ec);
}

}  // namespace
}  // namespace tableur
