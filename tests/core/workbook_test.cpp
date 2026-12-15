// Contract tests for the Workbook facade (ADR-0018). They use only the public API.
#include "tableur/engine/workbook.h"

#include <algorithm>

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

TEST(WorkbookCells, InvalidFormulaLeavesCellUnchanged) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "7").ok());
    const auto result = book.setCell(sheet, CellAddress{0, 0}, "=1+");
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::InvalidFormula);
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().text, "7");
}

TEST(WorkbookCells, FormulaCellShowsItsComputedValueAndText) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "=A1*3").ok());
    const auto view = book.cell(sheet, CellAddress{1, 0}).value();
    EXPECT_EQ(view.kind, CellKind::Number);
    EXPECT_DOUBLE_EQ(view.number, 6.0);
    EXPECT_EQ(view.text, "6");
    EXPECT_EQ(view.formula, "=A1*3");
}

TEST(WorkbookCells, EditingAPrecedentRecalculatesDependents) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "=A1+1").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "10").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().text, "11");
}

TEST(WorkbookCells, CycleShowsCircError) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "=B1").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "=A1").ok());
    const auto view = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(view.kind, CellKind::Error);
    EXPECT_EQ(view.error, ErrorValue::Circ);
    EXPECT_EQ(view.text, "#CIRC!");
}

TEST(WorkbookCells, FormulaAcrossSheetsFollowsRenameAndRemoval) {
    Workbook book = makeWorkbook();
    const SheetId first = firstSheet(book);
    const SheetId other = book.addSheet("Data").value();
    ASSERT_TRUE(book.setCell(other, CellAddress{0, 0}, "5").ok());
    ASSERT_TRUE(book.setCell(first, CellAddress{0, 0}, "=Data.A1+1").ok());
    EXPECT_EQ(book.cell(first, CellAddress{0, 0}).value().text, "6");

    ASSERT_TRUE(book.removeSheet(other).ok());
    const auto view = book.cell(first, CellAddress{0, 0}).value();
    EXPECT_EQ(view.error, ErrorValue::Ref);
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

TEST(WorkbookChanges, ListenerReceivesOneChangeSetPerCommand) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    int deliveries = 0;
    ChangeSet last;
    book.addChangeListener([&](const ChangeSet& changes) {
        ++deliveries;
        last = changes;
    });
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1").ok());
    EXPECT_EQ(deliveries, 1);
    ASSERT_EQ(last.cellsChanged.size(), 1u);
    EXPECT_EQ(last.cellsChanged[0].first, (CellAddress{0, 0}));
}

TEST(WorkbookChanges, DependentsAreRecalculatedAndReported) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2").ok());   // A1
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "=A1*10").ok());  // A2 depends on A1
    ASSERT_TRUE(book.setCell(sheet, CellAddress{5, 5}, "=3+3").ok());    // F6 is unrelated

    ChangeSet last;
    book.addChangeListener([&](const ChangeSet& changes) { last = changes; });
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "4").ok());

    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().text, "40");
    EXPECT_EQ(book.cell(sheet, CellAddress{5, 5}).value().text, "6");

    bool sawDependent = false;
    bool sawUnrelated = false;
    for (const RangeAddress& area : last.cellsChanged) {
        if (area.first == CellAddress{1, 0}) sawDependent = true;
        if (area.first == CellAddress{5, 5}) sawUnrelated = true;
    }
    EXPECT_TRUE(sawDependent);
    EXPECT_FALSE(sawUnrelated);
}

TEST(WorkbookChanges, RemovedListenerIsNotCalled) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    int calls = 0;
    const ListenerId id = book.addChangeListener([&](const ChangeSet&) { ++calls; });
    book.removeChangeListener(id);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1").ok());
    EXPECT_EQ(calls, 0);
}

TEST(WorkbookChanges, SheetCommandsReportSheetIds) {
    Workbook book = makeWorkbook();
    std::vector<SheetId> seen;
    book.addChangeListener([&](const ChangeSet& changes) {
        seen.insert(seen.end(), changes.sheetsChanged.begin(), changes.sheetsChanged.end());
    });
    const SheetId added = book.addSheet("Extra").value();
    EXPECT_NE(std::find(seen.begin(), seen.end(), added), seen.end());
}

TEST(WorkbookUndo, UndoAndRedoARename) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    EXPECT_FALSE(book.canUndo());
    EXPECT_EQ(book.undo().error().code, EngineError::Code::NothingToUndo);

    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "5").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "6").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().text, "6");

    ASSERT_TRUE(book.undo().ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().text, "5");
    EXPECT_TRUE(book.canRedo());

    ASSERT_TRUE(book.redo().ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().text, "6");
    EXPECT_EQ(book.redo().error().code, EngineError::Code::NothingToRedo);
}

TEST(WorkbookUndo, NewEditClearsRedoHistory) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1").ok());
    ASSERT_TRUE(book.undo().ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "2").ok());
    EXPECT_FALSE(book.canRedo());
}

TEST(WorkbookUndo, UndoesSheetCommands) {
    Workbook book = makeWorkbook();
    const SheetId added = book.addSheet("Temp").value();
    ASSERT_TRUE(book.undo().ok());
    for (const SheetInfo& info : book.sheets()) {
        EXPECT_NE(info.id, added);
    }
}

TEST(WorkbookStructure, InsertRowShiftsCellsAndFormulas) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1").ok());   // A1
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "2").ok());   // A2
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "=A2").ok()); // B1 refers to A2

    ASSERT_TRUE(book.insertRows(sheet, 0, 1).ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().kind, CellKind::Empty);
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().text, "1");
    EXPECT_EQ(book.cell(sheet, CellAddress{2, 0}).value().text, "2");
    // The formula moved down with its row from B1 to B2, and now reads A3.
    const auto moved = book.cell(sheet, CellAddress{1, 1}).value();
    EXPECT_EQ(moved.formula, "=A3");
    EXPECT_EQ(moved.text, "2");
}

TEST(WorkbookStructure, DeletingAReferencedRowGivesRefError) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "9").ok());   // A2
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "=A2+1").ok());
    ASSERT_TRUE(book.deleteRows(sheet, 1, 1).ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 1}).value().error, ErrorValue::Ref);
}

TEST(WorkbookStructure, RangesShrinkWhenRowsAreDeleted) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    for (std::uint32_t row = 0; row < 4; ++row) {
        ASSERT_TRUE(book.setCell(sheet, CellAddress{row, 0}, std::to_string(row + 1)).ok());  // 1..4
    }
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 2}, "=SUM(A1:A4)").ok());
    ASSERT_TRUE(book.deleteRows(sheet, 1, 2).ok());  // removes 2 and 3
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 2}).value().formula, "=SUM(A1:A2)");
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 2}).value().text, "5");
}

TEST(WorkbookStructure, InsertColumnStretchesRangesThatCrossIt) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "2").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 3}, "=SUM(A1:B1)").ok());
    ASSERT_TRUE(book.insertColumns(sheet, 1, 1).ok());  // new column B
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 4}).value().formula, "=SUM(A1:C1)");
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 4}).value().text, "3");
}

TEST(WorkbookStructure, UndoRestoresRowsAndFormulas) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "3").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "=A2").ok());
    ASSERT_TRUE(book.insertRows(sheet, 0, 5).ok());
    ASSERT_TRUE(book.undo().ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().text, "3");
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 1}).value().formula, "=A2");
}

TEST(WorkbookStructure, RejectsEditsThatWouldPushContentOffTheSheet) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1048575, 0}, "last").ok());
    EXPECT_EQ(book.insertRows(sheet, 0, 1).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.cell(sheet, CellAddress{1048575, 0}).value().text, "last");
}

TEST(WorkbookChanges, StructureChangesReportTheSheet) {
    Workbook book = makeWorkbook();
    const SheetId sheet = firstSheet(book);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "1").ok());
    bool structural = false;
    SheetId reported{};
    book.addChangeListener([&](const ChangeSet& changes) {
        structural = changes.structureChanged;
        if (!changes.changedRanges.empty()) reported = changes.changedRanges.front().sheet;
    });
    ASSERT_TRUE(book.insertRows(sheet, 0, 1).ok());
    EXPECT_TRUE(structural);
    EXPECT_EQ(reported, sheet);
}

}  // namespace
}  // namespace tableur
