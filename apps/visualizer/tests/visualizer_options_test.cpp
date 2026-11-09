#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string_view>
#include <vector>

#include "visualizer/VisualizerOptions.h"

namespace {
    using namespace scoof::visualizer;

    std::expected<VisualizerOptions, VisualizerError> parse(const std::vector<std::string_view>& args) {
        return parse_visualizer_options(args);
    }
}

TEST(VisualizerOptionsTest, OnlyTheInstrumentMustBeGiven) {
    const auto options = parse({"--instrument", "BTCUSDT-LINEAR.BYBIT"});
    ASSERT_TRUE(options) << options.error().detail;
    ASSERT_TRUE(options->request);
    EXPECT_EQ(options->request->instrument.value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(options->request->data, "history");
    EXPECT_EQ(options->request->bars.to_string(), "1-MINUTE-LAST");
    EXPECT_FALSE(options->request->from);
    EXPECT_FALSE(options->request->to);
    EXPECT_FALSE(options->help);
    EXPECT_FALSE(options->layout);
}

TEST(VisualizerOptionsTest, EachOptionIsTaken) {
    const auto options = parse({"--data", "bars", "--bars", "1-HOUR-LAST", "--from", "2026-11-01", "--to", "2026-11-03", "--instrument", "BTC-USDT-SWAP.OKX"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->request->data, "bars");
    EXPECT_EQ(options->request->bars.to_string(), "1-HOUR-LAST");
    EXPECT_EQ(options->request->from, std::chrono::sys_days(std::chrono::year(2026) / 11 / 1));
    EXPECT_EQ(options->request->to, std::chrono::sys_days(std::chrono::year(2026) / 11 / 3));
    EXPECT_EQ(options->request->instrument.value(), "BTC-USDT-SWAP.OKX");

    const auto layout = parse({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--layout", "viewer/layout.ini"});
    ASSERT_TRUE(layout) << layout.error().detail;
    EXPECT_EQ(layout->layout, std::filesystem::path("viewer/layout.ini"));
}

TEST(VisualizerOptionsTest, HelpNeedsNothingElse) {
    const auto options = parse({"--help"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);
    EXPECT_FALSE(options->request);
}

TEST(VisualizerOptionsTest, WhatIsNotAnOptionsValueIsRefused) {
    const auto errc = [](const std::vector<std::string_view>& args) { return parse(args).error().errc; };

    EXPECT_EQ(errc({}), VisualizerErrc::missing_value); // no --instrument
    EXPECT_EQ(errc({"--instrument"}), VisualizerErrc::missing_value);
    EXPECT_EQ(errc({"--instrument", "BTCUSDT"}), VisualizerErrc::invalid_value); // no venue
    EXPECT_EQ(errc({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--bars", "1-MINUTES-LAST"}), VisualizerErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--bars", "100-TICK-LAST"}), VisualizerErrc::invalid_value); // not of time
    EXPECT_EQ(errc({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--from", "2026-02-30"}), VisualizerErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--from", "2026-11-03", "--to", "2026-11-01"}), VisualizerErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--data", ""}), VisualizerErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--layout", ""}), VisualizerErrc::invalid_value);
    EXPECT_EQ(errc({"--instrument", "BTCUSDT-LINEAR.BYBIT", "--venue", "bybit"}), VisualizerErrc::unknown_option);
}
