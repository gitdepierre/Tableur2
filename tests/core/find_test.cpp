// Find on a sheet: row order, wrap-around, ASCII case folding and error cases (FR-P06, FR-E08 in part).
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

namespace tableur {
namespace {

class FindTest : public ::testing::Test {
protected:
    void SetUp() override {
        book = Workbook::create().value();
        sheet = book.sheets().front().id;
        ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "Rent").ok());
        ASSERT_TRUE(book.setCell(sheet, CellAddress{3, 2}, "rent again").ok());
        ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 5}, "Food").ok());
    }

    Workbook book = Workbook::create().value();
    SheetId sheet{};
};

TEST_F(FindTest, FindsTheFirstMatchAfterTheStartCellInRowOrder) {
    const auto first = book.find(sheet, "rent", CellAddress{0, 0});
    ASSERT_TRUE(first.ok());
    ASSERT_TRUE(first.value().has_value());
    EXPECT_EQ(*first.value(), (CellAddress{1, 0}));

    const auto second = book.find(sheet, "rent", CellAddress{1, 0});
    ASSERT_TRUE(second.value().has_value());
    EXPECT_EQ(*second.value(), (CellAddress{3, 2}));
}

TEST_F(FindTest, WrapsToTheStartWhenNothingFollows) {
    const auto wrapped = book.find(sheet, "food", CellAddress{3, 2});
    ASSERT_TRUE(wrapped.value().has_value());
    EXPECT_EQ(*wrapped.value(), (CellAddress{0, 5}));
}

TEST_F(FindTest, MatchesPartOfTheDisplayText) {
    ASSERT_TRUE(book.setCell(sheet, CellAddress{6, 0}, "1234.5").ok());
    const auto found = book.find(sheet, "234", CellAddress{0, 0});
    ASSERT_TRUE(found.value().has_value());
    EXPECT_EQ(*found.value(), (CellAddress{6, 0}));
}

TEST_F(FindTest, NothingFoundIsNotAnError) {
    const auto none = book.find(sheet, "missing", CellAddress{0, 0});
    ASSERT_TRUE(none.ok());
    EXPECT_FALSE(none.value().has_value());
}

TEST_F(FindTest, EmptyTextMatchesNothing) {
    const auto none = book.find(sheet, "", CellAddress{0, 0});
    ASSERT_TRUE(none.ok());
    EXPECT_FALSE(none.value().has_value());
}

TEST_F(FindTest, UnknownSheetIsAnError) {
    const auto bad = book.find(SheetId{999}, "rent", CellAddress{0, 0});
    EXPECT_FALSE(bad.ok());
}

}  // namespace
}  // namespace tableur
