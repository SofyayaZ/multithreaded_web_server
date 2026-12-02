#include "result.hpp"
#include <system_error>
#include <gtest/gtest.h>


TEST(ResultTest, HoldsValue) {
    Result<int> result{42};
    ASSERT_TRUE(result);
    EXPECT_TRUE(result.hasValue());
    EXPECT_EQ(result.value(), 42);
}

TEST(ResultTest, HoldsError) {
    const auto ec = std::make_error_code(std::errc::timed_out);
    Result<int> result{ec};
    ASSERT_FALSE(result);
    EXPECT_FALSE(result.hasValue());
    EXPECT_EQ(result.error(), ec);
}

TEST(ResultVoidTest, Success) {
    Result<void> result;
    ASSERT_TRUE(result);
    EXPECT_TRUE(result.hasValue());
}

TEST(ResultVoidTest, Error) {
    const auto ec = std::make_error_code(std::errc::timed_out);
    Result<void> result{ec};
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), ec);
}
