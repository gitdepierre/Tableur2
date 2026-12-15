#include "tableur/engine/address.h"

#include <gtest/gtest.h>

namespace tableur {

TEST(CellAddress, FormatsFirstCellAsA1) {
    EXPECT_EQ(toA1(CellAddress{0, 0}), "A1");
}

TEST(CellAddress, FormatsColumnLettersAtBoundaries) {
    EXPECT_EQ(toA1(CellAddress{0, 25}), "Z1");
    EXPECT_EQ(toA1(CellAddress{0, 26}), "AA1");
    EXPECT_EQ(toA1(CellAddress{0, 701}), "ZZ1");
    EXPECT_EQ(toA1(CellAddress{0, 702}), "AAA1");
    EXPECT_EQ(toA1(CellAddress{0, 16383}), "XFD1");
}

TEST(CellAddress, FormatsRowNumbersOneBased) {
    EXPECT_EQ(toA1(CellAddress{1048575, 0}), "A1048576");
}

TEST(CellAddress, ValidityFollowsSheetLimits) {
    EXPECT_TRUE((CellAddress{1048575, 16383}).isValid());
    EXPECT_FALSE((CellAddress{1048576, 0}).isValid());
    EXPECT_FALSE((CellAddress{0, 16384}).isValid());
}

TEST(RangeAddress, ValidityChecksBothCorners) {
    EXPECT_TRUE((RangeAddress{{0, 0}, {9, 9}}).isValid());
    EXPECT_FALSE((RangeAddress{{0, 0}, {1048576, 0}}).isValid());
}

TEST(ParseA1, ParsesCaseInsensitiveReferences) {
    const auto result = parseA1("b3");
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result.value(), (CellAddress{2, 1}));
}

TEST(ParseA1, RoundTripsEveryColumnBoundary) {
    for (std::uint16_t column : {0, 1, 25, 26, 51, 52, 701, 702, 16383}) {
        const CellAddress address{7, column};
        const auto parsed = parseA1(toA1(address));
        ASSERT_TRUE(parsed.ok()) << toA1(address);
        EXPECT_EQ(parsed.value(), address);
    }
}

TEST(ParseA1, RejectsMalformedText) {
    for (const char* text : {"", "A", "1", "A0", "A-1", "1A", "A1B", "A 1", "$A$1"}) {
        const auto result = parseA1(text);
        ASSERT_FALSE(result.ok()) << text;
        EXPECT_EQ(result.error().code, EngineError::Code::InvalidFormula) << text;
    }
}

TEST(ParseA1, RejectsOutOfRangeReferences) {
    const auto column = parseA1("XFE1");
    ASSERT_FALSE(column.ok());
    EXPECT_EQ(column.error().code, EngineError::Code::OutOfRange);

    const auto row = parseA1("A1048577");
    ASSERT_FALSE(row.ok());
    EXPECT_EQ(row.error().code, EngineError::Code::OutOfRange);
}

}  // namespace tableur
