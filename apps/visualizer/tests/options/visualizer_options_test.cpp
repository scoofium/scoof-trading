#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string_view>
#include <vector>

#include "cli/OptionErrc.h"
#include "visualizer/options/VisualizerOptions.h"

namespace {
    using namespace scoof::visualizer;
    using scoof::cli::OptionErrc;

    [[nodiscard]]
    std::expected<VisualizerOptions, scoof::cli::OptionError> parse(const std::vector<std::string_view>& args) {
        return parse_visualizer_options(args);
    }
}

TEST(VisualizerOptionsTest, NothingMustBeGiven) {
    const auto options = parse({});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->settings.data, "history");
    EXPECT_FALSE(options->settings.from);
    EXPECT_FALSE(options->settings.to);
    EXPECT_FALSE(options->instrument); // chosen in the window
    EXPECT_EQ(options->bars.to_string(), "1-MINUTE-LAST");
    EXPECT_FALSE(options->layout);
    EXPECT_FALSE(options->help);

    const auto data = parse({"--data", "bars"});
    ASSERT_TRUE(data) << data.error().detail;
    EXPECT_EQ(data->settings.data, "bars");
    EXPECT_FALSE(data->instrument);
}

TEST(VisualizerOptionsTest, EachOptionIsTaken) {
    const auto options = parse({"--data", "bars", "--bars", "1-HOUR-LAST", "--from", "2026-11-01", "--to", "2026-11-03", "--instrument", "BTC-USDT-SWAP.OKX",
                                "--layout", "viewer/layout.ini"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->settings.data, "bars");
    EXPECT_EQ(options->bars.to_string(), "1-HOUR-LAST");
    EXPECT_EQ(options->settings.from, std::chrono::sys_days(std::chrono::year(2026) / 11 / 1));
    EXPECT_EQ(options->settings.to, std::chrono::sys_days(std::chrono::year(2026) / 11 / 3));
    ASSERT_TRUE(options->instrument);
    EXPECT_EQ(options->instrument->value(), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(options->layout, std::filesystem::path("viewer/layout.ini"));
}

TEST(VisualizerOptionsTest, HelpIsTaken) {
    const auto options = parse({"--help"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);

    // Whatever else is amiss, of what only matters to what is shown, which help is not.
    const auto amiss = parse({"--bars", "1-HOUR-LAST", "--from", "2026-11-03", "--to", "2026-11-01", "-h"});
    ASSERT_TRUE(amiss) << amiss.error().detail;
    EXPECT_TRUE(amiss->help);
}

TEST(VisualizerOptionsTest, WhatIsNotAnOptionsValueIsRefused) {
    const auto errc = [](const std::vector<std::string_view>& args) { return parse(args).error().errc; };

    EXPECT_EQ(errc({"--instrument"}), OptionErrc::missing_value);
    EXPECT_EQ(errc({"--instrument", "BTCUSDT"}), OptionErrc::invalid_value); // no venue
    EXPECT_EQ(errc({"--bars", "1-MINUTES-LAST"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--bars", "100-TICK-LAST"}), OptionErrc::invalid_value); // not of time
    EXPECT_EQ(errc({"--from", "2026-02-30"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--from", "2026-11-03", "--to", "2026-11-01"}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--data", ""}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--layout", ""}), OptionErrc::invalid_value);
    EXPECT_EQ(errc({"--venue", "bybit"}), OptionErrc::unknown_option);
    EXPECT_EQ(errc({"history"}), OptionErrc::unknown_option); // --data names the directory
    EXPECT_EQ(errc({"--data", "--instrument", "BTC-USDT-SWAP.OKX"}), OptionErrc::missing_value);
    // Bars of the instrument shown at once, of none.
    EXPECT_EQ(errc({"--bars", "1-HOUR-LAST"}), OptionErrc::conflict);
}
