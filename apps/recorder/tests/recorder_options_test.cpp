// Tests for parse_recorder_options(): the recorder's command line.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/feed/FeedData.h"
#include "recorder/RecorderErrc.h"
#include "recorder/RecorderOptions.h"

namespace {
    using namespace std::chrono_literals;
    using scoof::adapter::FeedData;
    using scoof::recorder::parse_recorder_options;
    using scoof::recorder::RecorderErrc;

    auto parse(const std::vector<std::string_view>& args) {
        return parse_recorder_options(args);
    }
}

TEST(RecorderOptionsTest, DefaultsToEverythingOfTheVenuesDefaultInstrument) {
    const auto options = parse({});
    ASSERT_TRUE(options);
    EXPECT_EQ(options->venue, "bybit");
    EXPECT_TRUE(options->instruments.empty());
    EXPECT_EQ(options->data, (std::vector{FeedData::Trades, FeedData::Quotes, FeedData::Book, FeedData::Funding, FeedData::Liquidations}));
    EXPECT_EQ(options->out, "recordings");
    EXPECT_EQ(options->period, 1h);
    EXPECT_EQ(options->stats_every, 60s);
    EXPECT_EQ(options->duration, 0s);
}

TEST(RecorderOptionsTest, TakesEachOption) {
    const auto options = parse({"--venue", "okx", "--instrument", "BTC-USDT-SWAP.OKX", "--instrument", "ETH-USDT-SWAP.OKX", "--data", "books,trades,books",
                                "--out", "data/live", "--period", "15", "--stats", "0", "--seconds", "30"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->venue, "okx");
    EXPECT_EQ(options->instruments, (std::vector<std::string>{"BTC-USDT-SWAP.OKX", "ETH-USDT-SWAP.OKX"}));
    EXPECT_EQ(options->data, (std::vector{FeedData::Book, FeedData::Trades}));
    EXPECT_EQ(options->out, "data/live");
    EXPECT_EQ(options->period, 15min);
    EXPECT_EQ(options->stats_every, 0s);
    EXPECT_EQ(options->duration, 30s);
}

TEST(RecorderOptionsTest, RefusesWhatItCannotTake) {
    const auto errc = [](const std::vector<std::string_view>& args) {
        const auto options = parse(args);
        EXPECT_FALSE(options);
        return options ? RecorderErrc::invalid_value : options.error().errc;
    };
    EXPECT_EQ(errc({"--nope", "1"}), RecorderErrc::unknown_option);
    EXPECT_EQ(errc({"--venue"}), RecorderErrc::missing_value);
    EXPECT_EQ(errc({"--data", "bars"}), RecorderErrc::invalid_value);
    EXPECT_EQ(errc({"--data", "trades,"}), RecorderErrc::invalid_value);
    EXPECT_EQ(errc({"--period", "7"}), RecorderErrc::invalid_value);
    EXPECT_EQ(errc({"--period", "0"}), RecorderErrc::invalid_value);
    EXPECT_EQ(errc({"--seconds", "-1"}), RecorderErrc::invalid_value);
    EXPECT_EQ(errc({"--stats", "1x"}), RecorderErrc::invalid_value);
    EXPECT_EQ(errc({"--out", ""}), RecorderErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "A.B", "--instrument", "A.B"}), RecorderErrc::conflict);
}

TEST(RecorderOptionsTest, AsksForHelp) {
    const auto options = parse({"--help"});
    ASSERT_TRUE(options);
    EXPECT_TRUE(options->help);
}

TEST(RecorderOptionsTest, RedisIsWrittenToWhenNamed) {
    const std::array<std::string_view, 4> args{"--redis", "10.0.0.5:6380", "--redis-prefix", "rec-bybit"};
    const auto options = scoof::recorder::parse_recorder_options(args);
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->redis_host, "10.0.0.5");
    EXPECT_EQ(options->redis_port, "6380");
    EXPECT_EQ(options->redis_prefix, "rec-bybit");

    const std::array<std::string_view, 2> host{"--redis", "localhost"};
    EXPECT_EQ(scoof::recorder::parse_recorder_options(host)->redis_port, "6379");
    EXPECT_EQ(scoof::recorder::parse_recorder_options(std::array<std::string_view, 0>{})->redis_host, ""); // none by default

    const std::array<std::string_view, 2> bad{"--redis", "localhost:0"};
    EXPECT_EQ(scoof::recorder::parse_recorder_options(bad).error().detail, "--redis localhost:0: a host, and perhaps :port");
    const std::array<std::string_view, 2> prefix_alone{"--redis-prefix", "rec"};
    EXPECT_EQ(scoof::recorder::parse_recorder_options(prefix_alone).error().errc, scoof::recorder::RecorderErrc::conflict);
}
