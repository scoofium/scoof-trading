#include <gtest/gtest.h>

#include <string>

#include "ui/app/UiContext.h"
#include "ui/widget/TextFilter.h"

namespace {
    using scoof::ui::TextFilter;
}

TEST(TextFilterTest, NothingTypedPassesEverything) {
    const scoof::ui::UiContext context;
    const TextFilter filter;
    EXPECT_EQ(filter.typed(), "");
    EXPECT_TRUE(filter.passes("BTCUSDT-LINEAR.BYBIT 1-MINUTE-LAST"));
    EXPECT_TRUE(filter.passes(""));
}

TEST(TextFilterTest, AWordMustBeInAndAWordOfADashMustNot) {
    const scoof::ui::UiContext context;
    TextFilter filter;

    filter.set("BTC");
    EXPECT_EQ(filter.typed(), "BTC");
    EXPECT_TRUE(filter.passes("BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST"));
    EXPECT_TRUE(filter.passes("btcusdt")); // in any case
    EXPECT_FALSE(filter.passes("ETHUSDT-LINEAR.BYBIT 1-HOUR-LAST"));

    // One of several.
    filter.set("BTC,ETH");
    EXPECT_TRUE(filter.passes("ETHUSDT-LINEAR.BYBIT"));
    EXPECT_FALSE(filter.passes("SOLUSDT-LINEAR.BYBIT"));

    // None of those of a dash, alone or with others.
    filter.set("-SWAP");
    EXPECT_FALSE(filter.passes("BTC-USDT-SWAP.OKX 1-HOUR-LAST"));
    EXPECT_TRUE(filter.passes("BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST"));
    filter.set("BTC,-HOUR");
    EXPECT_TRUE(filter.passes("BTCUSDT-LINEAR.BYBIT 1-MINUTE-LAST"));
    EXPECT_FALSE(filter.passes("BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST"));

    filter.set("");
    EXPECT_TRUE(filter.passes("ETHUSDT-LINEAR.BYBIT"));
}

TEST(TextFilterTest, WhatIsTypedIsCutAtWhatTheBoxHolds) {
    const scoof::ui::UiContext context;
    TextFilter filter;
    filter.set(std::string(400, 'x'));
    EXPECT_EQ(filter.typed(), std::string(255, 'x'));

    // Moved, it keeps what was typed.
    const TextFilter moved = std::move(filter);
    EXPECT_EQ(moved.typed(), std::string(255, 'x'));
}
