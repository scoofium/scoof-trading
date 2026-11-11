// Tests for parse_downloader_options(): the downloader's command line.

#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include "cli/OptionErrc.h"
#include "cli/Venue.h"
#include "downloader/DownloaderOptions.h"
#include "model/bar/BarSpecification.h"

namespace {
    using namespace std::chrono;
    using scoof::BarSpecification;
    using scoof::cli::OptionErrc;
    using scoof::downloader::parse_downloader_options;

    auto parse(const std::vector<std::string_view>& args) {
        return parse_downloader_options(args);
    }

    // Why `args` are refused, after a --from that is fine; they must be.
    OptionErrc errc(std::vector<std::string_view> args) {
        args.insert(args.begin(), {"--from", "2026-10-01"});
        const auto options = parse(args);
        EXPECT_FALSE(options);
        return options ? OptionErrc::conflict : options.error().errc;
    }

    BarSpecification bars(const std::string_view text) {
        return *BarSpecification::from(text);
    }
}

TEST(DownloaderOptionsTest, NeedsOnlyTheFirstDay) {
    const auto options = parse({"--from", "2026-10-01"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->from, sys_days(2026y / October / 1d));
    EXPECT_FALSE(options->to);
    EXPECT_EQ(options->venue, scoof::cli::Venue::bybit);
    EXPECT_TRUE(options->instruments.empty());
    EXPECT_EQ(options->bars, std::vector{bars("1-MINUTE-LAST")});
    EXPECT_EQ(options->out, "history");
    EXPECT_EQ(options->pace, 150ms);
    EXPECT_EQ(options->retries, 5u);
    EXPECT_FALSE(options->help);
}

TEST(DownloaderOptionsTest, TakesEachOption) {
    const auto options = parse({"--venue", "okx", "--instrument", "BTC-USDT-SWAP.OKX", "--instrument", "ETH-USDT-SWAP.OKX", "--bars", "5-MINUTE-LAST,1-HOUR-LAST",
                                "--from", "2026-01-01", "--to", "2026-02-01", "--out", "data/bars", "--pace", "250", "--retries", "2"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->venue, scoof::cli::Venue::okx);
    EXPECT_EQ(options->instruments, (std::vector<std::string>{"BTC-USDT-SWAP.OKX", "ETH-USDT-SWAP.OKX"}));
    EXPECT_EQ(options->bars, (std::vector{bars("5-MINUTE-LAST"), bars("1-HOUR-LAST")}));
    EXPECT_EQ(options->from, sys_days(2026y / January / 1d));
    EXPECT_EQ(options->to, sys_days(2026y / February / 1d));
    EXPECT_EQ(options->out, "data/bars");
    EXPECT_EQ(options->pace, 250ms);
    EXPECT_EQ(options->retries, 2u);
}

TEST(DownloaderOptionsTest, HelpNeedsNothingElse) {
    const auto options = parse({"--help"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);
    EXPECT_TRUE(parse({"-h"})->help);
}

TEST(DownloaderOptionsTest, TheFirstDayMustBeGiven) {
    const auto options = parse({"--to", "2026-10-01"});
    ASSERT_FALSE(options);
    EXPECT_EQ(options.error().errc, OptionErrc::missing_value);
    EXPECT_EQ(options.error().detail, "--from: the first day to fetch must be given, as 2026-10-01");
}

TEST(DownloaderOptionsTest, TheDaysMustBeDaysInOrder) {
    EXPECT_EQ(parse({"--from", "1 October"}).error().detail, "--from 1 October: a day, as 2026-10-01");
    EXPECT_EQ(errc({"--to", "2026-02-30"}), OptionErrc::invalid_value);

    EXPECT_EQ(parse({"--from", "2026-10-02", "--to", "2026-10-01"}).error().detail, "--to 2026-10-01 is before --from 2026-10-02");
    EXPECT_TRUE(parse({"--from", "2026-10-01", "--to", "2026-10-01"})) << "one day";
}

TEST(DownloaderOptionsTest, BarsAreEachTakenOnce) {
    const auto options = parse({"--from", "2026-10-01", "--bars", "1-HOUR-LAST,1-MINUTE-LAST,1-HOUR-LAST"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->bars, (std::vector{bars("1-HOUR-LAST"), bars("1-MINUTE-LAST")}));
}

TEST(DownloaderOptionsTest, BarsAreOfASpanOfTimeAndTheLastPrice) {
    EXPECT_EQ(errc({"--bars", "minutes"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--bars", ""}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--bars", "1-MINUTE-LAST,"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--bars", "100-TICK-LAST"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--bars", "1-MINUTE-MID"}), OptionErrc::invalid_value);
}

TEST(DownloaderOptionsTest, NumbersAreWholeAndNotBelowZero) {
    EXPECT_EQ(errc({"--pace", "-1"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--pace", "1.5"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--pace", ""}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--retries", "-1"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--retries", "many"}), OptionErrc::invalid_value);

    const auto none = parse({"--from", "2026-10-01", "--pace", "0", "--retries", "0"});
    ASSERT_TRUE(none) << none.error().detail;
    EXPECT_EQ(none->pace, 0ms);
    EXPECT_EQ(none->retries, 0u);
}

TEST(DownloaderOptionsTest, RefusesWhatIsNotAnOptionsValue) {
    EXPECT_EQ(errc({"--instrument", ""}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "A.BYBIT", "--instrument", "A.BYBIT"}), OptionErrc::conflict);
    EXPECT_EQ(errc({"--out", ""}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--seconds", "30"}), OptionErrc::unknown_option);
    EXPECT_EQ(errc({"--out"}), OptionErrc::missing_value);
    EXPECT_EQ(errc({"--venue", "binance"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"stray"}), OptionErrc::unknown_option);
    // A value that is the next option is none: --out would otherwise be a directory "--help".
    EXPECT_EQ(errc({"--out", "--help"}), OptionErrc::missing_value);
}

TEST(DownloaderOptionsTest, HelpIsGivenWhateverElseIsAmiss) {
    // Days out of order, which only matter to a download, which help is not.
    const auto options = parse({"--from", "2026-10-02", "--to", "2026-10-01", "--help"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);
}
