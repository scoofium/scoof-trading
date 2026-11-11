// Tests for parse_inspector_options(): the inspector's command line.

#include <gtest/gtest.h>

#include <filesystem>
#include <string_view>
#include <vector>

#include "inspector/InspectorErrc.h"
#include "inspector/InspectorOptions.h"

namespace {
    using scoof::inspector::InspectorErrc;

    auto parse(const std::vector<std::string_view>& args) {
        return scoof::inspector::parse_inspector_options(args);
    }
}

TEST(InspectorOptionsTest, TakesPathsAndWhatToSayOfThem) {
    const auto options = parse({"a.parquet", "--columns", "data", "--raw"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->paths, (std::vector<std::filesystem::path>{"a.parquet", "data"}));
    EXPECT_TRUE(options->detail.columns);
    EXPECT_TRUE(options->detail.raw);
    EXPECT_FALSE(options->help);

    const auto plain = parse({"a.parquet"});
    ASSERT_TRUE(plain) << plain.error().detail;
    EXPECT_FALSE(plain->detail.columns);
    EXPECT_FALSE(plain->detail.raw);
}

TEST(InspectorOptionsTest, AfterTwoDashesEverythingIsAPath) {
    const auto options = parse({"--", "--raw", "-x"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->paths, (std::vector<std::filesystem::path>{"--raw", "-x"}));
    EXPECT_FALSE(options->detail.raw);
}

TEST(InspectorOptionsTest, HelpNeedsNoPath) {
    const auto options = parse({"--help"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);
}

TEST(InspectorOptionsTest, RefusesNoPathAndOptionsItDoesNotKnow) {
    const auto none = parse({"--columns"});
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, InspectorErrc::missing_value);
    const auto unknown = parse({"a.parquet", "--verbose"});
    ASSERT_FALSE(unknown);
    EXPECT_EQ(unknown.error().errc, InspectorErrc::unknown_option);
}
