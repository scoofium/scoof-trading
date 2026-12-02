// Tests for the values options take, as every program reads them.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "cli/OptionErrc.h"
#include "cli/OptionValues.h"
#include "cli/Venue.h"

namespace {
    using namespace std::chrono;
    namespace cli = scoof::cli;
    using cli::OptionErrc;
}

TEST(OptionValuesTest, NonEmpty) {
    EXPECT_EQ(cli::non_empty("--out", "data", "a directory"), "data");
    const auto none = cli::non_empty("--out", "", "a directory");
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(none.error().detail, "--out: a directory, not nothing");
}

TEST(OptionValuesTest, WholeNumbersWithinTheirRange) {
    EXPECT_EQ(cli::whole<std::int64_t>("--period", "60", "minutes", 1, 1440), 60);
    EXPECT_EQ(cli::whole<std::int64_t>("--period", "1440", "minutes", 1, 1440), 1440);
    for (const std::string_view refused: {"0", "1441", "-5", "sixty", "", "6 0"}) {
        const auto number = cli::whole<std::int64_t>("--period", refused, "minutes", 1, 1440);
        ASSERT_FALSE(number) << refused;
        EXPECT_EQ(number.error().errc, OptionErrc::invalid_value);
        EXPECT_EQ(number.error().detail, std::format("--period {}: minutes", refused));
    }
}

TEST(OptionValuesTest, Days) {
    EXPECT_EQ(cli::day("--from", "2026-10-01"), sys_days(2026y / October / 1d));
    for (const std::string_view refused: {"2026-02-30", "2026-10", "yesterday", "2026-10-01x"}) {
        const auto day = cli::day("--from", refused);
        ASSERT_FALSE(day) << refused;
        EXPECT_EQ(day.error().detail, std::format("--from {}: a day, as 2026-10-01", refused));
    }
}

TEST(OptionValuesTest, ListsOfNoEmptyPart) {
    EXPECT_EQ(cli::list("--data", "trades,quotes", "data"), (std::vector<std::string_view>{"trades", "quotes"}));
    EXPECT_EQ(cli::list("--data", "trades", "data"), (std::vector<std::string_view>{"trades"}));
    for (const std::string_view refused: {"", ",", "trades,", ",trades", "trades,,quotes"}) {
        const auto parts = cli::list("--data", refused, "data");
        ASSERT_FALSE(parts) << refused;
        EXPECT_EQ(parts.error().errc, OptionErrc::invalid_value);
    }
}

TEST(OptionValuesTest, AnOptionGivenAgainTakesEachValueOnce) {
    std::vector<std::string> instruments;
    ASSERT_TRUE(cli::add_once(instruments, "--instrument", "BTCUSDT-LINEAR.BYBIT", "an instrument id"));
    ASSERT_TRUE(cli::add_once(instruments, "--instrument", "ETHUSDT-LINEAR.BYBIT", "an instrument id"));
    const auto again = cli::add_once(instruments, "--instrument", "BTCUSDT-LINEAR.BYBIT", "an instrument id");
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().errc, OptionErrc::conflict);
    const auto none = cli::add_once(instruments, "--instrument", "", "an instrument id");
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(instruments, (std::vector<std::string>{"BTCUSDT-LINEAR.BYBIT", "ETHUSDT-LINEAR.BYBIT"}));
}

TEST(OptionValuesTest, Venues) {
    EXPECT_EQ(cli::parse_venue("--venue", "bybit"), cli::Venue::bybit);
    EXPECT_EQ(cli::parse_venue("--venue", "okx"), cli::Venue::okx);
    EXPECT_EQ(cli::parse_venue("--venue", "binance"), cli::Venue::binance);
    const auto other = cli::parse_venue("--venue", "kraken");
    ASSERT_FALSE(other);
    EXPECT_EQ(other.error().detail, "--venue kraken: no such venue: binance, bybit or okx");
    EXPECT_EQ(cli::default_instrument(cli::Venue::bybit), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(cli::default_instrument(cli::Venue::okx), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(cli::default_instrument(cli::Venue::binance), "BTCUSDT-LINEAR.BINANCE");
    EXPECT_EQ(cli::to_string(cli::Venue::okx), "okx");
}
