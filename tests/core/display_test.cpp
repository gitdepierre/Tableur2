#include "display.h"

#include <gtest/gtest.h>

namespace tableur {

TEST(DisplayText, ShowsGeneralNumbers) {
    EXPECT_EQ(displayText(CellValue::number(3.0)), "3");
    EXPECT_EQ(displayText(CellValue::number(0.1 + 0.2)), "0.3");
    EXPECT_EQ(displayText(CellValue::number(-0.0)), "0");
    EXPECT_EQ(displayText(CellValue::number(1e20)), "1E+20");
}

TEST(DisplayText, ShowsEveryKind) {
    EXPECT_EQ(displayText(CellValue{}), "");
    EXPECT_EQ(displayText(CellValue::text("hi")), "hi");
    EXPECT_EQ(displayText(CellValue::boolean(false)), "FALSE");
    EXPECT_EQ(displayText(CellValue::error(ErrorValue::NA)), "#N/A");
}

}  // namespace tableur
