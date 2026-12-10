// Tests for the strategy file: that a JSON text names a strategy and the parameters of its
// own, each kept as it is written, and that --config reads such a file.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <string>
#include <string_view>

#include "robot/setup/OptionErrc.h"
#include "robot/setup/StrategyFile.h"
#include "robot/setup/StrategyOptions.h"

namespace {
    using scoof::robot::OptionErrc;
    using scoof::robot::parse_strategy_json;
    using scoof::robot::StrategyOptions;
    using scoof::robot::take_strategy_option;

    // A file of `text` in the temporary directory, gone with the test.
    class TempFile final {
    public:
        explicit TempFile(const std::string_view text):
            path(std::filesystem::temp_directory_path() / std::format("librobot_strategy_{:08x}.json", std::random_device{}())) {
            std::ofstream(path, std::ios::binary) << text;
        }

        ~TempFile() {
            std::filesystem::remove(path);
        }

        TempFile(const TempFile&) = delete;
        TempFile& operator=(const TempFile&) = delete;

        std::filesystem::path path;
    };
}

TEST(StrategyFileTest, NamesAStrategyAndItsParameters) {
    const auto options = parse_strategy_json(R"({
        "strategy": "emacross",
        "params": { "instrument": "BTCUSDT-LINEAR.BYBIT", "qty": 0.001, "fast": 9, "ratio": 1.50, "venue-bars": true, "quiet": false, "bars": "5-MINUTE" }
    })");
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->strategy, "emacross");
    EXPECT_EQ(*options->params.find("instrument"), "BTCUSDT-LINEAR.BYBIT");
    // Numbers as they are written: a size is exact, and its digits are its precision.
    EXPECT_EQ(*options->params.find("qty"), "0.001");
    EXPECT_EQ(*options->params.find("fast"), "9");
    EXPECT_EQ(*options->params.find("ratio"), "1.50");
    EXPECT_EQ(*options->params.find("venue-bars"), "true");
    EXPECT_EQ(*options->params.find("quiet"), "false");
    EXPECT_EQ(*options->params.find("bars"), "5-MINUTE");
    EXPECT_EQ(options->params.given().size(), 7u);
}

TEST(StrategyFileTest, BothAreOptional) {
    const auto empty = parse_strategy_json("{}");
    ASSERT_TRUE(empty) << empty.error().detail;
    EXPECT_FALSE(empty->strategy);
    EXPECT_TRUE(empty->params.given().empty());

    const auto named = parse_strategy_json(R"({"strategy": "absorption"})");
    ASSERT_TRUE(named);
    EXPECT_EQ(named->strategy, "absorption");

    const auto params = parse_strategy_json(R"({"params": {"qty": "0.5", "last": -3}})");
    ASSERT_TRUE(params) << params.error().detail;
    EXPECT_FALSE(params->strategy);
    EXPECT_EQ(*params->params.find("qty"), "0.5"); // a number may be given as a string too
    EXPECT_EQ(*params->params.find("last"), "-3"); // the last of an object, with nothing after it
}

TEST(StrategyFileTest, WhatIsNotSuchAFileIsSaid) {
    const auto error = [](const std::string_view json) {
        const auto options = parse_strategy_json(json);
        EXPECT_FALSE(options) << json;
        return options ? std::string() : options.error().detail;
    };
    EXPECT_EQ(error("not json"), "not a JSON object of \"strategy\" and \"params\"");
    EXPECT_EQ(error("[1, 2]"), "not a JSON object of \"strategy\" and \"params\"");
    EXPECT_EQ(error(R"({"strategy": "emacross", "parms": {}})"), "\"parms\" is neither \"strategy\" nor \"params\"");
    EXPECT_EQ(error(R"({"strategy": 5})"), "\"strategy\" is not the name of one strategy");
    EXPECT_EQ(error(R"({"strategy": "a", "strategy": "b"})"), "\"strategy\" is not the name of one strategy");
    EXPECT_EQ(error(R"({"params": [1]})"), "\"params\" is not an object of the strategy's parameters");
    EXPECT_EQ(error(R"({"params": {"qty": [1]}})"), "the parameter \"qty\" is not a string, a number, true or false");
    EXPECT_EQ(error(R"({"params": {"qty": null}})"), "the parameter \"qty\" is not a string, a number, true or false");
    EXPECT_EQ(error(R"({"params": {"qty": {"x": 1}}})"), "the parameter \"qty\" is not a string, a number, true or false");
    EXPECT_EQ(error(R"({"params": {"qty": 1, "qty": 2}})"), "the parameter \"qty\" is given twice");
    EXPECT_EQ(error(R"({"params": {}, "params": {}})"), "\"params\" is given twice");

    EXPECT_EQ(parse_strategy_json("not json").error().errc, OptionErrc::invalid_file);
}

TEST(StrategyFileTest, ConfigReadsTheFileItNames) {
    const TempFile file(R"({"strategy": "buyandhold", "params": {"lots": 20}})");
    const std::string path = file.path.string();
    const std::array<std::string_view, 3> args{"--config", path, "--quiet"};
    StrategyOptions options;
    std::size_t i = 0;
    const auto took = take_strategy_option(args, i, options);
    ASSERT_TRUE(took) << took.error().detail;
    EXPECT_TRUE(*took);
    EXPECT_EQ(i, 1u); // at the file's name
    EXPECT_EQ(options.strategy, "buyandhold");
    EXPECT_EQ(*options.params.find("lots"), "20");
    EXPECT_EQ(options.file, path); // what it was read from

    // Any other argument is left for the program's own options.
    i = 2;
    const auto left = take_strategy_option(args, i, options);
    ASSERT_TRUE(left);
    EXPECT_FALSE(*left);
    EXPECT_EQ(i, 2u);

    // One strategy is run: a second file is refused.
    i = 0;
    const auto again = take_strategy_option(args, i, options);
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().errc, OptionErrc::conflict);
}

TEST(StrategyFileTest, AFileThatCannotBeUsedIsSaidWithItsName) {
    StrategyOptions options;
    std::size_t i = 0;
    const std::array<std::string_view, 1> missing{"--config"};
    const auto no_name = take_strategy_option(missing, i, options);
    ASSERT_FALSE(no_name);
    EXPECT_EQ(no_name.error().errc, OptionErrc::missing_value);

    // An option is no file's name: --help is asked for, not a file of that name.
    i = 0;
    const std::array<std::string_view, 2> option{"--config", "--help"};
    const auto not_a_name = take_strategy_option(option, i, options);
    ASSERT_FALSE(not_a_name);
    EXPECT_EQ(not_a_name.error().errc, OptionErrc::missing_value);

    i = 0;
    const std::array<std::string_view, 2> nowhere{"--config", "/no/such/strategy.json"};
    const auto unreadable = take_strategy_option(nowhere, i, options);
    ASSERT_FALSE(unreadable);
    EXPECT_EQ(unreadable.error().errc, OptionErrc::unreadable_file);
    EXPECT_EQ(unreadable.error().detail, "/no/such/strategy.json cannot be read");

    const TempFile file(R"({"strategy": )");
    const std::string path = file.path.string();
    const std::array<std::string_view, 2> broken{"--config", path};
    i = 0;
    const auto invalid = take_strategy_option(broken, i, options);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().errc, OptionErrc::invalid_file);
    EXPECT_TRUE(invalid.error().detail.starts_with(path)) << invalid.error().detail;
    EXPECT_FALSE(options.strategy); // nothing was taken of it
}

TEST(StrategyFileTest, ASecondConfigIsRefusedThoughTheFirstSetNothing) {
    // {} asks for the first strategy at its fallbacks: nothing set, but a file read all the same.
    const TempFile empty("{}");
    const TempFile other(R"({"strategy": "buyandhold"})");
    const std::string first = empty.path.string();
    const std::string second = other.path.string();
    const std::array<std::string_view, 4> args{"--config", first, "--config", second};
    StrategyOptions options;
    std::size_t i = 0;
    ASSERT_TRUE(take_strategy_option(args, i, options));
    i = 2;
    const auto again = take_strategy_option(args, i, options);
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().errc, OptionErrc::conflict);
    EXPECT_FALSE(options.strategy); // the second was not read
}
