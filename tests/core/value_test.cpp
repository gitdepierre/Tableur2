#include "tableur/engine/cell_view.h"
#include "tableur/engine/error.h"
#include "tableur/engine/value.h"

#include <gtest/gtest.h>

namespace tableur {

TEST(CellValue, DefaultIsEmpty) {
    const CellValue value;
    EXPECT_EQ(value.kind(), CellKind::Empty);
    EXPECT_FALSE(value.asNumber().has_value());
}

TEST(CellValue, ReportsKindAndPayload) {
    EXPECT_EQ(CellValue::number(2.5).kind(), CellKind::Number);
    EXPECT_EQ(CellValue::number(2.5).asNumber(), 2.5);

    EXPECT_EQ(CellValue::text("abc").kind(), CellKind::Text);
    EXPECT_EQ(CellValue::text("abc").asText(), "abc");

    EXPECT_EQ(CellValue::boolean(true).kind(), CellKind::Boolean);
    EXPECT_EQ(CellValue::boolean(true).asBoolean(), true);

    EXPECT_EQ(CellValue::error(ErrorValue::Div0).kind(), CellKind::Error);
    EXPECT_EQ(CellValue::error(ErrorValue::Div0).asError(), ErrorValue::Div0);
}

TEST(CellValue, AccessorsReturnNulloptForOtherKinds) {
    const auto number = CellValue::number(1.0);
    EXPECT_FALSE(number.asText().has_value());
    EXPECT_FALSE(number.asBoolean().has_value());
    EXPECT_FALSE(number.asError().has_value());
}

TEST(CellValue, CompareByKindAndPayload) {
    EXPECT_EQ(CellValue::number(1.0), CellValue::number(1.0));
    EXPECT_NE(CellValue::number(1.0), CellValue::text("1"));
    EXPECT_NE(CellValue::boolean(true), CellValue::number(1.0));
}

TEST(ErrorValue, UsesDisplayForm) {
    EXPECT_EQ(errorValueText(ErrorValue::Div0), "#DIV/0!");
    EXPECT_EQ(errorValueText(ErrorValue::Value), "#VALUE!");
    EXPECT_EQ(errorValueText(ErrorValue::Ref), "#REF!");
    EXPECT_EQ(errorValueText(ErrorValue::Name), "#NAME?");
    EXPECT_EQ(errorValueText(ErrorValue::NA), "#N/A");
    EXPECT_EQ(errorValueText(ErrorValue::Num), "#NUM!");
    EXPECT_EQ(errorValueText(ErrorValue::Null), "#NULL!");
    EXPECT_EQ(errorValueText(ErrorValue::Circ), "#CIRC!");
}

TEST(CellView, DefaultsToEmptyCellWithDefaultStyle) {
    const CellView view;
    EXPECT_EQ(view.kind, CellKind::Empty);
    EXPECT_TRUE(view.text.empty());
    EXPECT_TRUE(view.formula.empty());
    EXPECT_EQ(view.style, StyleId{0});
}

}  // namespace tableur
