#include <gtest/gtest.h>

#include "Price.h"

static_assert(sizeof(scoof::Price<4>) == 8);

TEST(Price, CanConstructStaticPrecision) {
    const scoof::Price<4> price(123, 4);
    EXPECT_EQ(sizeof(price), 8);
}
