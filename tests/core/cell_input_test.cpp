#include "cell_input.h"

#include <gtest/gtest.h>

namespace tableur {

TEST(ParseCellInput, RecognisesNumbers) {
    EXPECT_EQ(parseCellInput("12").value().asNumber(), 12.0);
    EXPECT_EQ(parseCellInput("-3.5").value().asNumber(), -3.5);
    EXPECT_EQ(parseCellInput("+.25").value().asNumber(), 0.25);
    EXPECT_EQ(parseCellInput("1e3").value().asNumber(), 1000.0);
}

TEST(ParseCellInput, KeepsLookalikesAsText) {
    for (const char* text : {"inf", "nan", "0x1A", "1,000", "12abc", "1e", "."}) {
        const auto value = parseCellInput(text);
        ASSERT_TRUE(value.ok()) << text;
        EXPECT_EQ(value.value().kind(), CellKind::Text) << text;
    }
}

TEST(ParseCellInput, EmptyInputIsEmptyValue) {
    const auto value = parseCellInput("  ");
    ASSERT_TRUE(value.ok());
    EXPECT_EQ(value.value().kind(), CellKind::Empty);
}

TEST(ParseCellInput, RejectsFormulasForNow) {
    EXPECT_FALSE(parseCellInput("=SUM(A1:A2)").ok());
}

}  // namespace tableur
