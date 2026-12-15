// Contract tests that the real engine and the fake (tests/fakes) must both pass (ARCHITECTURE section 2).
// They cover the calls the fake implements, with constants only.
#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

#include "../fakes/fake_workbook.h"
#include "tableur/engine/workbook.h"

namespace tableur {
namespace {

using fakes::FakeWorkbook;

template <typename Book>
class WorkbookContract : public ::testing::Test {};

using Implementations = ::testing::Types<Workbook, FakeWorkbook>;
TYPED_TEST_SUITE(WorkbookContract, Implementations);

TYPED_TEST(WorkbookContract, StartsWithOneSheetNamedSheet1) {
    TypeParam book = TypeParam::create().value();
    const auto sheets = book.sheets();
    ASSERT_EQ(sheets.size(), 1u);
    EXPECT_EQ(sheets[0].name, "Sheet1");
}

TYPED_TEST(WorkbookContract, StoresNumbersTextAndBooleans) {
    TypeParam book = TypeParam::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2.5").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "label").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 2}, "TRUE").ok());

    const CellView number = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(number.kind, CellKind::Number);
    EXPECT_EQ(number.number, 2.5);
    EXPECT_EQ(number.text, "2.5");
    EXPECT_EQ(number.input, "2.5");

    const CellView text = book.cell(sheet, CellAddress{0, 1}).value();
    EXPECT_EQ(text.kind, CellKind::Text);
    EXPECT_EQ(text.text, "label");

    const CellView flag = book.cell(sheet, CellAddress{0, 2}).value();
    EXPECT_EQ(flag.kind, CellKind::Boolean);
    EXPECT_EQ(flag.text, "TRUE");
}

TYPED_TEST(WorkbookContract, EmptyInputClearsACell) {
    TypeParam book = TypeParam::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{3, 3}, "7").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{3, 3}, "").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{3, 3}).value().kind, CellKind::Empty);
}

TYPED_TEST(WorkbookContract, RejectsUnknownSheetsAndOutOfRangeCells) {
    TypeParam book = TypeParam::create().value();
    const SheetId sheet = book.sheets().front().id;
    EXPECT_EQ(book.setCell(SheetId{99}, CellAddress{0, 0}, "1").error().code, EngineError::Code::NoSuchSheet);
    EXPECT_EQ(book.cell(SheetId{99}, CellAddress{0, 0}).error().code, EngineError::Code::NoSuchSheet);
    EXPECT_EQ(book.setCell(sheet, CellAddress{kMaxRows, 0}, "1").error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.cell(sheet, CellAddress{0, kMaxColumns}).error().code, EngineError::Code::OutOfRange);
}

TYPED_TEST(WorkbookContract, SheetNamesAreUniqueIgnoringCase) {
    TypeParam book = TypeParam::create().value();
    ASSERT_TRUE(book.addSheet("Costs").ok());
    EXPECT_EQ(book.addSheet("costs").error().code, EngineError::Code::NameInUse);
    EXPECT_EQ(book.addSheet("Bad:name").error().code, EngineError::Code::InvalidName);
    EXPECT_EQ(book.sheets().size(), 2u);
}

TYPED_TEST(WorkbookContract, ListenersHearOnlySuccessfulEdits) {
    TypeParam book = TypeParam::create().value();
    const SheetId sheet = book.sheets().front().id;
    int calls = 0;
    ChangeSet last;
    const ListenerId id = book.addChangeListener([&](const ChangeSet& changes) {
        ++calls;
        last = changes;
    });

    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 2}, "5").ok());
    EXPECT_EQ(calls, 1);
    ASSERT_EQ(last.changedRanges.size(), 1u);
    EXPECT_EQ(last.changedRanges[0].sheet, sheet);
    EXPECT_EQ(last.changedRanges[0].area, (RangeAddress{CellAddress{1, 2}, CellAddress{1, 2}}));

    EXPECT_FALSE(book.setCell(SheetId{99}, CellAddress{0, 0}, "1").ok());
    EXPECT_EQ(calls, 1);

    book.removeChangeListener(id);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 2}, "6").ok());
    EXPECT_EQ(calls, 1);
}

}  // namespace
}  // namespace tableur
