// Tests for reading the environment.

#include <gtest/gtest.h>

#include <cstring>
#include <optional>
#include <string>

#include "cli/Environment.h"

namespace {
    namespace cli = scoof::cli;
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
