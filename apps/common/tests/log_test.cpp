// Tests for Log, console_log()'s stamps, and the environment.

#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cli/ConsoleLog.h"
#include "cli/Environment.h"
#include "cli/Log.h"

namespace {
    using namespace std::chrono;
    namespace cli = scoof::cli;
}

TEST(LogTest, LinesGoWhereTheyAreToldAndNowhereElse) {
    std::vector<std::string> info;
    std::vector<std::string> errors;
    const cli::Log log{
        .info = [&info](const std::string_view line) { info.emplace_back(line); },
        .error = [&errors](const std::string_view line) { errors.emplace_back(line); },
    };
    log.info_line("recording");
    log.error_line("lost");
    EXPECT_EQ(info, std::vector<std::string>{"recording"});
    EXPECT_EQ(errors, std::vector<std::string>{"lost"});

    // A log of nothing says nothing, rather than failing.
    const cli::Log silent;
    silent.info_line("dropped");
    silent.error_line("dropped");
}

TEST(LogTest, ConsoleLinesAreStampedToTheSecondUtc) {
    const auto now = sys_days(2026y / November / 1d) + 10h + 2min + 3s + 999ms;
    EXPECT_EQ(cli::stamped_line(now, "recording trades"), "2026-11-01 10:02:03 recording trades");
}

TEST(EnvironmentTest, AValueSetToNothingIsNone) {
    const cli::EnvLookup env = [](const char* name) -> const char* {
        if (std::strcmp(name, "SET") == 0) {
            return "value";
        }
        if (std::strcmp(name, "EMPTY") == 0) {
            return "";
        }
        return nullptr;
    };
    EXPECT_EQ(cli::environment_value(env, "SET"), std::optional<std::string>("value"));
    EXPECT_FALSE(cli::environment_value(env, "EMPTY"));
    EXPECT_FALSE(cli::environment_value(env, "UNSET"));
    EXPECT_FALSE(cli::environment_value({}, "SET"));
}
