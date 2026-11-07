#include <cstdint>

#include <gtest/gtest.h>

#include "tools/str/WholeNumber.h"

using scoof::whole_number;

TEST(WholeNumberTest, AllOfTheTextIsTheNumber) {
    EXPECT_EQ(whole_number<std::int64_t>("0"), 0);
    EXPECT_EQ(whole_number<std::int64_t>("42"), 42);
    EXPECT_EQ(whole_number<std::int64_t>("-7"), -7);
    EXPECT_EQ(whole_number<std::uint32_t>("4294967295"), 4294967295u);
}

TEST(WholeNumberTest, AnythingElseIsNone) {
    EXPECT_FALSE(whole_number<std::int64_t>(""));
    EXPECT_FALSE(whole_number<std::int64_t>("12x"));
    EXPECT_FALSE(whole_number<std::int64_t>(" 12"));
    EXPECT_FALSE(whole_number<std::int64_t>("+12"));
    EXPECT_FALSE(whole_number<std::int64_t>("1.5"));
    EXPECT_FALSE(whole_number<std::uint32_t>("-1"));
}

TEST(WholeNumberTest, ANumberOutOfTheTypesRangeIsNone) {
    EXPECT_FALSE(whole_number<std::uint32_t>("4294967296"));
    EXPECT_FALSE(whole_number<std::int8_t>("128"));
    EXPECT_EQ(whole_number<std::int8_t>("-128"), -128);
}

static_assert(whole_number<int>("17") == 17, "usable in constant expressions");
