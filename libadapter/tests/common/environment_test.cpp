#include <gtest/gtest.h>

#include <format>

#include "adapter/common/Environment.h"

using scoof::adapter::Environment;
using scoof::adapter::parse_environment;

TEST(EnvironmentTest, EnvironmentsAreNamedBothWays) {
    for (const Environment environment: {Environment::mainnet, Environment::testnet, Environment::demo}) {
        EXPECT_EQ(parse_environment(to_string(environment)), environment);
    }
    EXPECT_FALSE(parse_environment("Demo"));
}

TEST(EnvironmentTest, FormatsAsItsName) {
    EXPECT_EQ(std::format("{} {}", Environment::demo, Environment::mainnet), "demo mainnet");
    // A value no enumerator has, as a number read from outside could be, still has a name.
    EXPECT_EQ(to_string(static_cast<Environment>(9)), "?");
}
