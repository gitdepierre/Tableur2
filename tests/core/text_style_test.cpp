// Font family and size, underline, strikethrough and wrap (FR-S01, FR-S04): patches, validation, and the ODS round
// trip.
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <unistd.h>

namespace tableur {
namespace {

namespace fs = std::filesystem;

RangeAddress one(std::uint32_t row, std::uint16_t column) {
    return RangeAddress{CellAddress{row, column}, CellAddress{row, column}};
}

TEST(TextStyle, PatchChangesOnlyTheTextProperties) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "a").ok());
    StylePatch font;
    font.fontFamily = std::string("Georgia");
    font.fontSize = 14;
    font.underline = true;
    font.strikethrough = true;
    font.wrap = true;
    ASSERT_TRUE(book.formatRange(sheet, one(0, 0), font).ok());

    const CellStyle style = book.style(book.cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.fontFamily, "Georgia");
    EXPECT_EQ(style.fontSize, 14);
    EXPECT_TRUE(style.underline);
    EXPECT_TRUE(style.strikethrough);
    EXPECT_TRUE(style.wrap);
    EXPECT_FALSE(style.bold);
}

TEST(TextStyle, FontSizeOutOfRangeIsRejected) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    StylePatch zero;
    zero.fontSize = 0;
    EXPECT_EQ(book.formatRange(sheet, one(0, 0), zero).error().code, EngineError::Code::OutOfRange);
    StylePatch huge;
    huge.fontSize = 401;
    EXPECT_EQ(book.formatRange(sheet, one(0, 0), huge).error().code, EngineError::Code::OutOfRange);
}

TEST(TextStyle, SurvivesASaveAndReopen) {
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-text-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    {
        Workbook book = Workbook::create().value();
        const SheetId sheet = book.sheets().front().id;
        ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "styled").ok());
        StylePatch patch;
        patch.fontFamily = std::string("Helvetica");
        patch.fontSize = 18;
        patch.underline = true;
        patch.strikethrough = true;
        patch.wrap = true;
        ASSERT_TRUE(book.formatRange(sheet, one(0, 0), patch).ok());
        ASSERT_TRUE(book.save(folder / "styled.ods").ok());
    }
    Workbook reopened = Workbook::open(folder / "styled.ods").value();
    const SheetId sheet = reopened.sheets().front().id;
    const CellStyle style = reopened.style(reopened.cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.fontFamily, "Helvetica");
    EXPECT_EQ(style.fontSize, 18);
    EXPECT_TRUE(style.underline);
    EXPECT_TRUE(style.strikethrough);
    EXPECT_TRUE(style.wrap);
    std::error_code ec;
    fs::remove_all(folder, ec);
}

}  // namespace
}  // namespace tableur
