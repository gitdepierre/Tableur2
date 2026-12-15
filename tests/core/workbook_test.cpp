// Contract tests for the Workbook facade (ADR-0018). They use only the public API.
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

namespace tableur {
namespace {

Workbook makeWorkbook() {
    auto created = Workbook::create();
    EXPECT_TRUE(created.ok());
    return std::move(created).value();
}

SheetId firstSheet(const Workbook& book) {
    return book.sheets().front().id;
}

TEST(WorkbookCreate, StartsWithOneSheetNamedSheet1) {
    const Workbook book = makeWorkbook();
    const auto sheets = book.sheets();
    ASSERT_EQ(sheets.size(), 1u);
    EXPECT_EQ(sheets[0].name, "Sheet1");
    EXPECT_FALSE(sheets[0].hidden);
}

TEST(WorkbookSheets, AddsRenamesAndRemoves) {
    Workbook book = makeWorkbook();
    const auto added = book.addSheet("Budget");
    ASSERT_TRUE(added.ok());
    EXPECT_EQ(book.sheets().size(), 2u);

    ASSERT_TRUE(book.renameSheet(added.value(), "Costs").ok());
    EXPECT_EQ(book.sheets()[1].name, "Costs");

    ASSERT_TRUE(book.removeSheet(added.value()).ok());
    EXPECT_EQ(book.sheets().size(), 1u);
}

TEST(WorkbookSheets, RejectsDuplicateNamesIgnoringCase) {
    Workbook book = makeWorkbook();
    const auto result = book.addSheet("sheet1");
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::NameInUse);
}

TEST(WorkbookSheets, RenameKeepsOwnNameAllowed) {
    Workbook book = makeWorkbook();
    EXPECT_TRUE(book.renameSheet(firstSheet(book), "SHEET1").ok());
}

TEST(WorkbookSheets, RejectsEmptyAndForbiddenNames) {
    Workbook book = makeWorkbook();
    for (const char* name : {"", "   ", "a.b", "a[1]", "Q&A/x", "it's"}) {
        const auto result = book.addSheet(name);
        ASSERT_FALSE(result.ok()) << name;
        EXPECT_EQ(result.error().code, EngineError::Code::InvalidName) << name;
    }
}

TEST(WorkbookSheets, KeepsAtLeastOneSheet) {
    Workbook book = makeWorkbook();
    const auto result = book.removeSheet(firstSheet(book));
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::LastSheet);
}

TEST(WorkbookSheets, UnknownSheetIsAnError) {
    Workbook book = makeWorkbook();
    const SheetId missing{999};
    EXPECT_EQ(book.renameSheet(missing, "X").error().code, EngineError::Code::NoSuchSheet);
    EXPECT_EQ(book.removeSheet(missing).error().code, EngineError::Code::NoSuchSheet);
    EXPECT_EQ(book.cell(missing, CellAddress{0, 0}).error().code, EngineError::Code::NoSuchSheet);
    EXPECT_EQ(book.setCell(missing, CellAddress{0, 0}, "1").error().code, EngineError::Code::NoSuchSheet);
}

TEST(WorkbookSheets, IdsAreNotReusedAfterRemoval) {
    Workbook book = makeWorkbook();
    const SheetId first = firstSheet(book);
    const SheetId added = book.addSheet("Two").value();
    ASSERT_TRUE(book.removeSheet(added).ok());
    const SheetId next = book.addSheet("Three").value();
    EXPECT_NE(next, added);
    EXPECT_NE(next, first);
}

TEST(WorkbookCells, EmptyCellReadsAsEmptyView) {
    const Workbook book = makeWorkbook();
    const auto view = book.cell(firstSheet(book), CellAddress{4, 4});
    ASSERT_TRUE(view.ok());
    EXPECT_EQ(view.value().kind, CellKind::Empty);
    EXPECT_TRUE(view.value().text.empty());
}

TEST(WorkbookCells, StoresNumbersWithGeneralDisplayText) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "42.5").ok());
    const auto view = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(view.kind, CellKind::Number);
    EXPECT_DOUBLE_EQ(view.number, 42.5);
    EXPECT_EQ(view.text, "42.5");
}

TEST(WorkbookCells, StoresTextBooleansAndClearsCells) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 1}, "Total").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 1}).value().text, "Total");

    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 2}, "true").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 2}).value().kind, CellKind::Boolean);
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 2}).value().text, "TRUE");

    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 1}, "   ").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 1}).value().kind, CellKind::Empty);
}

TEST(WorkbookCells, RejectsOutOfRangeAddresses) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    EXPECT_EQ(book.setCell(sheet, CellAddress{1048576, 0}, "1").error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 16384}).error().code, EngineError::Code::OutOfRange);
}

TEST(WorkbookCells, FormulasAreRejectedUntilF3) {
    Workbook book = makeWorkbook();
    const auto result = book.setCell(firstSheet(book), CellAddress{0, 0}, "=1+1");
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::InvalidFormula);
}

TEST(WorkbookCells, CellsStayPerSheet) {
    Workbook book = makeWorkbook();
    const SheetId first = firstSheet(book);
    const SheetId second = book.addSheet("Other").value();
    ASSERT_TRUE(book.setCell(first, CellAddress{0, 0}, "1").ok());
    EXPECT_EQ(book.cell(second, CellAddress{0, 0}).value().kind, CellKind::Empty);
}

TEST(WorkbookRange, ReturnsRowMajorCopies) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "2").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "3").ok());

    const auto cells = book.range(sheet, RangeAddress{{0, 0}, {1, 1}});
    ASSERT_TRUE(cells.ok());
    const auto& values = cells.value();
    ASSERT_EQ(values.size(), 4u);
    EXPECT_EQ(values[0].text, "1");
    EXPECT_EQ(values[1].text, "2");
    EXPECT_EQ(values[2].text, "3");
    EXPECT_EQ(values[3].kind, CellKind::Empty);
}

TEST(WorkbookRange, RejectsReversedCorners) {
    const Workbook book = makeWorkbook();
    const auto result = book.range(firstSheet(book), RangeAddress{{2, 2}, {0, 0}});
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::OutOfRange);
}

TEST(WorkbookMove, MovedWorkbookKeepsItsContent) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "9").ok());
    Workbook moved = std::move(book);
    EXPECT_EQ(moved.cell(sheet, CellAddress{0, 0}).value().text, "9");
}

}  // namespace
}  // namespace tableur
