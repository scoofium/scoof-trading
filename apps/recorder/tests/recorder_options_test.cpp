// Tests for parse_recorder_options(): the recorder's command line.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/feed/FeedData.h"
#include "cli/OptionErrc.h"
#include "cli/Venue.h"
#include "recorder/RecorderOptions.h"

namespace {
    using namespace std::chrono_literals;
    using scoof::adapter::FeedData;
    using scoof::recorder::parse_recorder_options;
    using scoof::cli::OptionErrc;

    auto parse(const std::vector<std::string_view>& args) {
        return parse_recorder_options(args);
    }
}

TEST(RecorderOptionsTest, DefaultsToEverythingOfTheVenuesDefaultInstrument) {
    const auto options = parse({});
    ASSERT_TRUE(options);
    EXPECT_EQ(options->venue, scoof::cli::Venue::bybit);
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
    EXPECT_EQ(options->venue, scoof::cli::Venue::okx);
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
        return options ? OptionErrc::invalid_value : options.error().errc;
    };
    EXPECT_EQ(errc({"--nope", "1"}), OptionErrc::unknown_option);
    EXPECT_EQ(errc({"--venue"}), OptionErrc::missing_value);
    EXPECT_EQ(errc({"--data", "bars"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--data", "trades,"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--period", "7"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--period", "0"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--seconds", "-1"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--stats", "1x"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--out", ""}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "A.B", "--instrument", "A.B"}), OptionErrc::conflict);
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
    EXPECT_EQ(scoof::recorder::parse_recorder_options(prefix_alone).error().errc, OptionErrc::conflict);
}

TEST(RecorderOptionsTest, RefusesAVenueOrValueThatIsNone) {
    const auto venue = parse({"--venue", "binance"});
    ASSERT_FALSE(venue);
    EXPECT_EQ(venue.error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(venue.error().detail, "--venue binance: no such venue: bybit or okx");
    // The next option is no value: --out would otherwise be a directory "--seconds".
    const auto out = parse({"--out", "--seconds", "30"});
    ASSERT_FALSE(out);
    EXPECT_EQ(out.error().errc, OptionErrc::missing_value);
    // Nor is the recorder given operands.
    EXPECT_EQ(parse({"recordings"}).error().errc, OptionErrc::unknown_option);
}

TEST(RecorderOptionsTest, HelpIsGivenWhateverElseIsAmiss) {
    // --redis-prefix without --redis, which only matters to a recording, which help is not.
    const auto options = parse({"--redis-prefix", "eu", "--help"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);
}
