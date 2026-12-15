#include "tableur/engine/result.h"

#include <gtest/gtest.h>

namespace tableur {
namespace {

Result<int> divide(int a, int b) {
    if (b == 0) {
        return EngineError{EngineError::Code::InvalidFormula, "division by zero"};
    }
    return a / b;
}

Result<void> requirePositive(int value) {
    if (value <= 0) {
        return EngineError{EngineError::Code::OutOfRange, "must be positive"};
    }
    return {};
}

TEST(Result, HoldsValueOnSuccess) {
    const auto result = divide(10, 2);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(static_cast<bool>(result));
    EXPECT_EQ(result.value(), 5);
}

TEST(Result, HoldsErrorOnFailure) {
    const auto result = divide(1, 0);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::InvalidFormula);
    EXPECT_EQ(result.error().message, "division by zero");
}

TEST(Result, MovesValueOut) {
    Result<std::string> result(std::string("hello"));
    std::string moved = std::move(result).value();
    EXPECT_EQ(moved, "hello");
}

TEST(ResultVoid, SucceedsWithoutValue) {
    EXPECT_TRUE(requirePositive(1).ok());
}

TEST(ResultVoid, ReportsError) {
    const auto result = requirePositive(0);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::OutOfRange);
}

}  // namespace
}  // namespace tableur
