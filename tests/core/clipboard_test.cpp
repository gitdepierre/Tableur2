// Copy, paste, paste text and clear on ranges (FR-E05), and the raw input that editing uses.
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

namespace tableur {
namespace {

RangeAddress area(std::uint32_t row1, std::uint16_t col1, std::uint32_t row2, std::uint16_t col2) {
    return RangeAddress{CellAddress{row1, col1}, CellAddress{row2, col2}};
}

class ClipboardTest : public ::testing::Test {
protected:
    void SetUp() override {
        book = Workbook::create().value();
        sheet = book.sheets().front().id;
    }
    Workbook book = Workbook::create().value();
    SheetId sheet;
};

TEST_F(ClipboardTest, InputIsTheTextThatEditingShows) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1234.5").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "=A1*2").ok());
    CellStyle money;
    money.number = NumberFormat{NumberFormatKind::Fixed, 2, true};
    ASSERT_TRUE(book.setStyle(sheet, area(0, 0, 0, 0), money).ok());

    const CellView number = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(number.text, "1,234.50");  // what the grid shows
    EXPECT_EQ(number.input, "1234.5");   // what editing starts from, so the value is kept
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 1}).value().input, "=A1*2");
    EXPECT_EQ(book.cell(sheet, CellAddress{9, 9}).value().input, "");
}

TEST_F(ClipboardTest, PasteCopiesValuesAndStyles) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "Name").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "7").ok());
    CellStyle bold;
    bold.bold = true;
    ASSERT_TRUE(book.setStyle(sheet, area(0, 0, 0, 0), bold).ok());

    const ClipboardPayload payload = book.copy(sheet, area(0, 0, 0, 1)).value();
    ASSERT_TRUE(book.paste(sheet, CellAddress{4, 3}, payload).ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{4, 3}).value().text, "Name");
    EXPECT_TRUE(book.style(book.cell(sheet, CellAddress{4, 3}).value().style).bold);
    EXPECT_EQ(book.cell(sheet, CellAddress{4, 4}).value().number, 7);
}

TEST_F(ClipboardTest, RelativeReferencesMoveAndAbsoluteOnesStay) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2").ok());   // A1
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "=A1*10").ok());  // B1
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 2}, "=$A$1+A1").ok());  // C1
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "5").ok());          // A2

    const ClipboardPayload payload = book.copy(sheet, area(0, 1, 0, 2)).value();
    ASSERT_TRUE(book.paste(sheet, CellAddress{1, 1}, payload).ok());  // B2:C2
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 1}).value().formula, "=A2*10");
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 2}).value().formula, "=$A$1+A2");
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 1}).value().number, 50);  // 5 * 10
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 2}).value().number, 7);   // 2 + 5
}

TEST_F(ClipboardTest, ReferenceThatLeavesTheSheetBecomesRef) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "=A1").ok());  // A2 refers to A1
    const ClipboardPayload payload = book.copy(sheet, area(1, 0, 1, 0)).value();
    ASSERT_TRUE(book.paste(sheet, CellAddress{0, 0}, payload).ok());  // one row up: A1 would move to row 0 - 1
    const CellView view = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(view.kind, CellKind::Error);
    EXPECT_EQ(view.error, ErrorValue::Ref);
}

TEST_F(ClipboardTest, PasteIsOneUndoStep) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "x").ok());
    const ClipboardPayload payload = book.copy(sheet, area(0, 0, 1, 1)).value();
    ASSERT_TRUE(book.paste(sheet, CellAddress{5, 5}, payload).ok());
    ASSERT_TRUE(book.undo().ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{5, 5}).value().kind, CellKind::Empty);
    EXPECT_FALSE(book.canUndo() && book.cell(sheet, CellAddress{0, 0}).value().text.empty());
}

TEST_F(ClipboardTest, CopyGivesTabSeparatedDisplayText) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "a,b").ok());  // text with a comma
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "2").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 1}, "3").ok());
    EXPECT_EQ(book.copy(sheet, area(0, 0, 1, 1)).value().text, "a,b\t2\n\t3\n");
}

TEST_F(ClipboardTest, PasteTextReadsTabSeparatedRows) {
    ASSERT_TRUE(book.pasteText(sheet, CellAddress{2, 1}, "1\tlabel\n2\t\"two\nlines\"\n").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{2, 1}).value().number, 1);
    EXPECT_EQ(book.cell(sheet, CellAddress{2, 2}).value().text, "label");
    EXPECT_EQ(book.cell(sheet, CellAddress{3, 2}).value().text, "two\nlines");
}

TEST_F(ClipboardTest, PasteTextFormulasAreNotShifted) {
    ASSERT_TRUE(book.pasteText(sheet, CellAddress{3, 3}, "=A1+1").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{3, 3}).value().formula, "=A1+1");
}

TEST_F(ClipboardTest, ClearRangeRemovesContentAndKeepsStyle) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "keep?").ok());
    CellStyle italic;
    italic.italic = true;
    ASSERT_TRUE(book.setStyle(sheet, area(0, 0, 0, 0), italic).ok());
    ASSERT_TRUE(book.clearRange(sheet, area(0, 0, 9, 9)).ok());

    const CellView cleared = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(cleared.kind, CellKind::Empty);
    EXPECT_TRUE(book.style(cleared.style).italic);

    ASSERT_TRUE(book.undo().ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().text, "keep?");
}

TEST_F(ClipboardTest, RejectsBadPayloadsAndAreas) {
    ClipboardPayload broken;
    broken.rows = 2;
    broken.columns = 2;
    broken.cells.resize(3);
    EXPECT_EQ(book.paste(sheet, CellAddress{0, 0}, broken).error().code, EngineError::Code::OutOfRange);

    ClipboardPayload good = book.copy(sheet, area(0, 0, 1, 1)).value();
    EXPECT_EQ(book.paste(sheet, CellAddress{kMaxRows - 1, 0}, good).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.copy(sheet, area(0, 0, kMaxRows - 1, kMaxColumns - 1)).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.copy(SheetId{99}, area(0, 0, 0, 0)).error().code, EngineError::Code::NoSuchSheet);
}

}  // namespace
}  // namespace tableur
