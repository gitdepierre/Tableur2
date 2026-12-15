// Formula results through the Workbook facade, covering operators, errors and the function set.
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

namespace tableur {
namespace {

// Puts `formula` into A1 of a new workbook (with the given cell inputs in column A from row 2) and
// returns the displayed text of A1.
std::string evaluate(const std::string& formula, const std::vector<std::string>& column = {}) {
    auto created = Workbook::create();
    EXPECT_TRUE(created.ok());
    Workbook book = std::move(created).value();
    const SheetId sheet = book.sheets().front().id;
    for (std::size_t i = 0; i < column.size(); ++i) {
        EXPECT_TRUE(book.setCell(sheet, CellAddress{static_cast<std::uint32_t>(i + 1), 0}, column[i]).ok());
    }
    const auto set = book.setCell(sheet, CellAddress{0, 5}, formula);
    EXPECT_TRUE(set.ok()) << formula;
    return book.cell(sheet, CellAddress{0, 5}).value().text;
}

TEST(FormulaOperators, ArithmeticAndPrecedence) {
    EXPECT_EQ(evaluate("=1+2*3"), "7");
    EXPECT_EQ(evaluate("=(1+2)*3"), "9");
    EXPECT_EQ(evaluate("=2^10"), "1024");
    EXPECT_EQ(evaluate("=-2^2"), "4");
    EXPECT_EQ(evaluate("=50%*4"), "2");
    EXPECT_EQ(evaluate("=\"ab\"&\"cd\"&1"), "abcd1");
    EXPECT_EQ(evaluate("=1=1"), "TRUE");
    EXPECT_EQ(evaluate("=\"a\"<\"B\""), "TRUE");
    EXPECT_EQ(evaluate("=0.1+0.2"), "0.3");
}

TEST(FormulaOperators, ErrorsPropagateAndDivisionByZeroIsDiv0) {
    EXPECT_EQ(evaluate("=1/0"), "#DIV/0!");
    EXPECT_EQ(evaluate("=1+\"x\""), "#VALUE!");
    EXPECT_EQ(evaluate("=1+(1/0)"), "#DIV/0!");
    EXPECT_EQ(evaluate("=NOSUCH(1)"), "#NAME?");
    EXPECT_EQ(evaluate("=SQRT(-1)"), "#NUM!");
}

TEST(FormulaOperators, NumericTextAndBlanksCoerce) {
    EXPECT_EQ(evaluate("=\"3\"+2"), "5");
    EXPECT_EQ(evaluate("=TRUE+TRUE"), "2");
    EXPECT_EQ(evaluate("=B9+1"), "1");
}

TEST(FormulaFunctions, AggregatesIgnoreTextInRanges) {
    const std::vector<std::string> data = {"1", "2", "x", "", "4"};
    EXPECT_EQ(evaluate("=SUM(A2:A6)", data), "7");
    EXPECT_EQ(evaluate("=AVERAGE(A2:A6)", data), "2.33333333333333");
    EXPECT_EQ(evaluate("=MIN(A2:A6)", data), "1");
    EXPECT_EQ(evaluate("=MAX(A2:A6,10)", data), "10");
    EXPECT_EQ(evaluate("=COUNT(A2:A6)", data), "3");
    EXPECT_EQ(evaluate("=COUNTA(A2:A6)", data), "4");
    EXPECT_EQ(evaluate("=AVERAGE(B2:B3)", data), "#DIV/0!");
}

TEST(FormulaFunctions, ErrorInRangePropagates) {
    EXPECT_EQ(evaluate("=SUM(A2:A3)", {"1", "=1/0"}), "#DIV/0!");
}

TEST(FormulaFunctions, LogicalFunctions) {
    EXPECT_EQ(evaluate("=AND(TRUE,1<2)"), "TRUE");
    EXPECT_EQ(evaluate("=OR(FALSE,0)"), "FALSE");
    EXPECT_EQ(evaluate("=NOT(FALSE)"), "TRUE");
    EXPECT_EQ(evaluate("=IF(1>2,\"a\",\"b\")"), "b");
    EXPECT_EQ(evaluate("=IF(TRUE,1/0,2)"), "#DIV/0!");
    EXPECT_EQ(evaluate("=IF(FALSE,1/0,2)"), "2");
    EXPECT_EQ(evaluate("=IFERROR(1/0,\"oops\")"), "oops");
    EXPECT_EQ(evaluate("=IFERROR(4,\"oops\")"), "4");
}

TEST(FormulaFunctions, RoundingAndArithmetic) {
    EXPECT_EQ(evaluate("=ROUND(2.5,0)"), "3");
    EXPECT_EQ(evaluate("=ROUND(-2.5,0)"), "-3");
    EXPECT_EQ(evaluate("=ROUND(3.14159,2)"), "3.14");
    EXPECT_EQ(evaluate("=ROUNDUP(3.101,2)"), "3.11");
    EXPECT_EQ(evaluate("=ROUNDDOWN(-3.999,1)"), "-3.9");
    EXPECT_EQ(evaluate("=ABS(-7)"), "7");
    EXPECT_EQ(evaluate("=INT(-2.5)"), "-3");
    EXPECT_EQ(evaluate("=MOD(-7,3)"), "2");
    EXPECT_EQ(evaluate("=MOD(1,0)"), "#DIV/0!");
    EXPECT_EQ(evaluate("=POWER(2,8)"), "256");
    EXPECT_EQ(evaluate("=SQRT(16)"), "4");
}

TEST(FormulaFunctions, TextFunctions) {
    EXPECT_EQ(evaluate("=LEN(\"héllo\")"), "5");
    EXPECT_EQ(evaluate("=LEFT(\"budget\",3)"), "bud");
    EXPECT_EQ(evaluate("=RIGHT(\"budget\",3)"), "get");
    EXPECT_EQ(evaluate("=MID(\"budget\",2,3)"), "udg");
    EXPECT_EQ(evaluate("=UPPER(\"abc\")&LOWER(\"DEF\")"), "ABCdef");
    EXPECT_EQ(evaluate("=TRIM(\"  a   b  \")"), "a b");
    EXPECT_EQ(evaluate("=CONCATENATE(\"x\",1,TRUE)"), "x1TRUE");
}

TEST(FormulaFunctions, DatesUseSerialNumbers) {
    // Serial 46371 is 2026-12-15 with the 1899-12-30 epoch used by Calc.
    EXPECT_EQ(evaluate("=DATE(2026,12,15)"), "46371");
    EXPECT_EQ(evaluate("=YEAR(46371)"), "2026");
    EXPECT_EQ(evaluate("=MONTH(46371)"), "12");
    EXPECT_EQ(evaluate("=DAY(46371)"), "15");
    EXPECT_EQ(evaluate("=DATE(2026,13,1)"), evaluate("=DATE(2027,1,1)"));
    EXPECT_EQ(evaluate("=DATE(1900,1,1)"), "2");  // Calc counts from 1899-12-30
}

TEST(FormulaFunctions, LookupAndIndex) {
    const std::vector<std::string> keys = {"1", "3", "5", "7"};
    EXPECT_EQ(evaluate("=MATCH(5,A2:A5,0)", keys), "3");
    EXPECT_EQ(evaluate("=MATCH(4,A2:A5,1)", keys), "2");
    EXPECT_EQ(evaluate("=MATCH(4,A2:A5,0)", keys), "#N/A");
    EXPECT_EQ(evaluate("=INDEX(A2:A5,2)", keys), "3");
    EXPECT_EQ(evaluate("=INDEX(A2:A5,9)", keys), "#REF!");
    EXPECT_EQ(evaluate("=VLOOKUP(6,A2:A5,1)", keys), "5");
    EXPECT_EQ(evaluate("=VLOOKUP(3,A2:A5,1,FALSE)", keys), "3");
    EXPECT_EQ(evaluate("=VLOOKUP(4,A2:A5,1,FALSE)", keys), "#N/A");
}

TEST(FormulaFunctions, InformationFunctions) {
    EXPECT_EQ(evaluate("=ISERROR(1/0)"), "TRUE");
    EXPECT_EQ(evaluate("=ISBLANK(B9)"), "TRUE");
    EXPECT_EQ(evaluate("=ISNUMBER(\"1\")"), "FALSE");
    EXPECT_EQ(evaluate("=ISTEXT(\"a\")"), "TRUE");
}

}  // namespace
}  // namespace tableur
