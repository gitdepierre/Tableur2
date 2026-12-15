// Parser and printer tests for both formula syntaxes (ADR-0009).
#include "formula/ast.h"
#include "formula/parser.h"

#include <gtest/gtest.h>

namespace tableur::formula {
namespace {

std::string roundTripA1(const std::string& body) {
    auto parsed = parseFormula(body, Syntax::A1);
    EXPECT_TRUE(parsed.ok()) << body;
    return parsed.ok() ? printFormula(*parsed.value(), Syntax::A1) : "";
}

TEST(FormulaParser, RoundTripsA1Syntax) {
    EXPECT_EQ(roundTripA1("SUM(A1:B10)"), "SUM(A1:B10)");
    EXPECT_EQ(roundTripA1("sum(a1 ; b2)"), "SUM(A1,B2)");
    EXPECT_EQ(roundTripA1("$A$1+B2"), "$A$1+B2");
    EXPECT_EQ(roundTripA1("Sheet2.C3*2"), "Sheet2.C3*2");
    EXPECT_EQ(roundTripA1("'My Sheet'.A1"), "'My Sheet'.A1");
    EXPECT_EQ(roundTripA1("A:B"), "A:B");
    EXPECT_EQ(roundTripA1("1:3"), "1:3");
    EXPECT_EQ(roundTripA1("\"say \"\"hi\"\"\"&\"!\""), "\"say \"\"hi\"\"\"&\"!\"");
}

TEST(FormulaParser, FollowsCalcPrecedence) {
    // Power binds tighter than multiplication, and unary minus binds tighter than power.
    EXPECT_EQ(roundTripA1("1+2*3^2"), "1+2*3^2");
    EXPECT_EQ(roundTripA1("(1+2)*3"), "(1+2)*3");
    EXPECT_EQ(roundTripA1("-2^2"), "-2^2");
    EXPECT_EQ(roundTripA1("2^3^2"), "2^3^2");
    EXPECT_EQ(roundTripA1("2^(3^2)"), "2^(3^2)");
    EXPECT_EQ(roundTripA1("1&2=12"), "1&2=12");
    EXPECT_EQ(roundTripA1("50%*2"), "50%*2");
}

TEST(FormulaParser, RoundTripsOpenFormulaSyntax) {
    auto parsed = parseFormula("SUM([.A1:.B10]; [Data.C3])", Syntax::OpenFormula);
    ASSERT_TRUE(parsed.ok());
    EXPECT_EQ(printFormula(*parsed.value(), Syntax::OpenFormula), "SUM([.A1:.B10];[Data.C3])");
    EXPECT_EQ(printFormula(*parsed.value(), Syntax::A1), "SUM(A1:B10,Data.C3)");
}

TEST(FormulaParser, ReadsTheSameTreeFromBothSyntaxes) {
    auto a1 = parseFormula("IF(A1>0,\"yes\",B2)", Syntax::A1);
    auto of = parseFormula("IF([.A1]>0;\"yes\";[.B2])", Syntax::OpenFormula);
    ASSERT_TRUE(a1.ok());
    ASSERT_TRUE(of.ok());
    EXPECT_EQ(printFormula(*a1.value(), Syntax::A1), printFormula(*of.value(), Syntax::A1));
}

TEST(FormulaParser, UnknownNameIsNameError) {
    auto parsed = parseFormula("Foo+1", Syntax::A1);
    ASSERT_TRUE(parsed.ok());
    EXPECT_EQ(printFormula(*parsed.value(), Syntax::A1), "#NAME?+1");
}

TEST(FormulaParser, RejectsSyntaxErrors) {
    for (const char* body : {"", "1+", "SUM(1", "(1", "\"open", "1 2", "1,2)", "A1:1"}) {
        const auto parsed = parseFormula(body, Syntax::A1);
        EXPECT_FALSE(parsed.ok()) << body;
    }
}

TEST(FormulaParser, ReportsReferencesForDependencyTracking) {
    auto parsed = parseFormula("A1+SUM(B1:B3,Other.C4)", Syntax::A1);
    ASSERT_TRUE(parsed.ok());
    std::vector<Reference> refs;
    collectReferences(*parsed.value(), refs);
    ASSERT_EQ(refs.size(), 3u);
    EXPECT_EQ(refs[0].first.address, (CellAddress{0, 0}));
    EXPECT_EQ(refs[2].sheet, "Other");
}

}  // namespace
}  // namespace tableur::formula
