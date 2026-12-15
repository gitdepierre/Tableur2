// Cell styles, number formats and their storage (ADR-0016, FR-F06).
#include "display.h"
#include "style_pool.h"
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace tableur {
namespace {

namespace fs = std::filesystem;

NumberFormat fixed(std::uint8_t decimals, bool grouping = false) {
    return NumberFormat{NumberFormatKind::Fixed, decimals, grouping};
}

NumberFormat percent(std::uint8_t decimals) {
    return NumberFormat{NumberFormatKind::Percent, decimals, false};
}

TEST(FormatValue, FixedDecimalsRoundAndGroup) {
    EXPECT_EQ(formatValue(CellValue::number(3.14159), fixed(2)), "3.14");
    EXPECT_EQ(formatValue(CellValue::number(2), fixed(2)), "2.00");
    EXPECT_EQ(formatValue(CellValue::number(1234567.891), fixed(1, true)), "1,234,567.9");
    EXPECT_EQ(formatValue(CellValue::number(999), fixed(0, true)), "999");
    EXPECT_EQ(formatValue(CellValue::number(-1234.5), fixed(2, true)), "-1,234.50");
}

TEST(FormatValue, RoundingToZeroDropsTheMinusSign) {
    EXPECT_EQ(formatValue(CellValue::number(-0.001), fixed(2)), "0.00");
    EXPECT_EQ(formatValue(CellValue::number(-0.0), fixed(0)), "0");
}

TEST(FormatValue, PercentMultipliesByOneHundred) {
    EXPECT_EQ(formatValue(CellValue::number(0.256), percent(1)), "25.6%");
    EXPECT_EQ(formatValue(CellValue::number(1), percent(0)), "100%");
}

TEST(FormatValue, OnlyNumbersChange) {
    EXPECT_EQ(formatValue(CellValue::text("abc"), fixed(2)), "abc");
    EXPECT_EQ(formatValue(CellValue::boolean(true), percent(2)), "TRUE");
    EXPECT_EQ(formatValue(CellValue::number(2.5), NumberFormat{}), "2.5");
}

TEST(StylePool, DeduplicatesAndKeepsDefaultAtZero) {
    StylePool pool;
    EXPECT_EQ(pool.intern(CellStyle{}).value, 0u);
    CellStyle bold;
    bold.bold = true;
    const StyleId first = pool.intern(bold);
    EXPECT_EQ(pool.intern(bold), first);
    EXPECT_TRUE(pool.get(first).bold);
    EXPECT_EQ(pool.get(StyleId{999}), CellStyle{});
}

TEST(Styles, SetStyleCoversEmptyCellsAndFormatsText) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1234.5").ok());
    CellStyle money;
    money.number = fixed(2, true);
    money.bold = true;
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{1, 1}}, money).ok());

    const CellView filled = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(filled.text, "1,234.50");
    EXPECT_TRUE(book.style(filled.style).bold);
    EXPECT_NE(book.cell(sheet, CellAddress{1, 1}).value().style.value, 0u);  // empty but styled
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 1}).value().kind, CellKind::Empty);
}

TEST(Styles, EditingKeepsTheStyleAndClearingKeepsItToo) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    CellStyle italic;
    italic.italic = true;
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, italic).ok());

    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "hello").ok());
    EXPECT_TRUE(book.style(book.cell(sheet, CellAddress{0, 0}).value().style).italic);

    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "").ok());
    const CellView cleared = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(cleared.kind, CellKind::Empty);
    EXPECT_TRUE(book.style(cleared.style).italic);
}

TEST(Styles, SetStyleIsUndoable) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    CellStyle bold;
    bold.bold = true;
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, bold).ok());
    EXPECT_NE(book.cell(sheet, CellAddress{0, 0}).value().style.value, 0u);
    ASSERT_TRUE(book.undo().ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().style.value, 0u);
    ASSERT_TRUE(book.redo().ok());
    EXPECT_TRUE(book.style(book.cell(sheet, CellAddress{0, 0}).value().style).bold);
}

TEST(Styles, RejectsBadInput) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    CellStyle style;
    EXPECT_EQ(book.setStyle(SheetId{99}, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, style).error().code,
              EngineError::Code::NoSuchSheet);
    EXPECT_EQ(book.setStyle(sheet, RangeAddress{CellAddress{2, 0}, CellAddress{0, 0}}, style).error().code,
              EngineError::Code::OutOfRange);
    style.textColor = 0x1000000;
    EXPECT_EQ(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, style).error().code,
              EngineError::Code::OutOfRange);
}

TEST(Styles, KeptThroughOdsSaveAndOpen) {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / ("tableur-style-" + std::to_string(::getpid()));
    fs::create_directories(folder);

    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    CellStyle header;
    header.bold = true;
    header.italic = true;
    header.textColor = 0x336699;
    header.fillColor = 0xFFFF00;
    header.align = HorizontalAlign::Center;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "Total").ok());
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, header).ok());
    CellStyle money;
    money.number = fixed(2, true);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "1234.5").ok());
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{1, 0}, CellAddress{1, 0}}, money).ok());
    CellStyle share;
    share.number = percent(1);
    share.align = HorizontalAlign::Right;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{2, 0}, "0.256").ok());
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{2, 0}, CellAddress{2, 0}}, share).ok());
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{4, 4}, CellAddress{4, 4}}, header).ok());
    ASSERT_TRUE(book.save(folder / "styled.ods").ok());

    Workbook loaded = Workbook::open(folder / "styled.ods").value();
    const SheetId loadedSheet = loaded.sheets().front().id;

    const CellStyle head = loaded.style(loaded.cell(loadedSheet, CellAddress{0, 0}).value().style);
    EXPECT_TRUE(head.bold);
    EXPECT_TRUE(head.italic);
    EXPECT_EQ(head.textColor, 0x336699u);
    ASSERT_TRUE(head.fillColor.has_value());
    EXPECT_EQ(*head.fillColor, 0xFFFF00u);
    EXPECT_EQ(head.align, HorizontalAlign::Center);

    const CellView amount = loaded.cell(loadedSheet, CellAddress{1, 0}).value();
    EXPECT_EQ(amount.text, "1,234.50");
    EXPECT_EQ(loaded.style(amount.style).number, money.number);

    const CellView ratio = loaded.cell(loadedSheet, CellAddress{2, 0}).value();
    EXPECT_EQ(ratio.text, "25.6%");
    EXPECT_EQ(loaded.style(ratio.style).align, HorizontalAlign::Right);

    const CellView emptyStyled = loaded.cell(loadedSheet, CellAddress{4, 4}).value();
    EXPECT_EQ(emptyStyled.kind, CellKind::Empty);
    EXPECT_TRUE(loaded.style(emptyStyled.style).bold);

    fs::remove_all(folder);
}

TEST(Styles, CsvExportUsesFormattedText) {
    const fs::path folder = fs::temp_directory_path() / ("tableur-style-csv-" + std::to_string(::getpid()));
    fs::create_directories(folder);

    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "0.5").ok());
    CellStyle percentStyle;
    percentStyle.number = percent(0);
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, percentStyle).ok());
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{3, 0}, CellAddress{3, 0}}, percentStyle).ok());
    ASSERT_TRUE(book.exportCsv(sheet, folder / "f.csv").ok());

    std::ifstream in(folder / "f.csv");
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(content, "50%\n");  // the styled empty cell at row 4 adds no line
    fs::remove_all(folder);
}

TEST(Styles, FormatChangesOnlyTheProperties) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "a").ok());
    CellStyle colours;
    colours.textColor = 0xFF0000;
    colours.fillColor = 0x00FF00;
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, colours).ok());

    StylePatch bold;
    bold.bold = true;
    ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{1, 1}}, bold).ok());

    const CellStyle kept = book.style(book.cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_TRUE(kept.bold);
    EXPECT_EQ(kept.textColor, 0xFF0000u);  // not reset by the bold change
    ASSERT_TRUE(kept.fillColor.has_value());
    EXPECT_TRUE(book.style(book.cell(sheet, CellAddress{1, 1}).value().style).bold);  // empty cells too

    ASSERT_TRUE(book.undo().ok());
    EXPECT_FALSE(book.style(book.cell(sheet, CellAddress{1, 1}).value().style).bold);
}

TEST(Styles, PatchCanClearTheFill) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    CellStyle filled;
    filled.fillColor = 0x123456;
    ASSERT_TRUE(book.setStyle(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, filled).ok());
    StylePatch clear;
    clear.clearFill = true;
    ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, clear).ok());
    EXPECT_FALSE(book.style(book.cell(sheet, CellAddress{0, 0}).value().style).fillColor.has_value());
}

TEST(Styles, FormatRejectsBadInputAndHugeAreas) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    StylePatch badColour;
    badColour.textColor = 0x1000000;
    EXPECT_EQ(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, badColour).error().code,
              EngineError::Code::OutOfRange);
    StylePatch bold;
    bold.bold = true;
    EXPECT_EQ(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{kMaxRows - 1, kMaxColumns - 1}}, bold)
                  .error()
                  .code,
              EngineError::Code::OutOfRange);
}

}  // namespace
}  // namespace tableur
