#include <gtest/gtest.h>

#include "adapter/common/Environment.h"

using scoof::adapter::Environment;
using scoof::adapter::parse_environment;

TEST(EnvironmentTest, EnvironmentsAreNamedBothWays) {
    for (const Environment environment: {Environment::mainnet, Environment::testnet, Environment::demo}) {
        EXPECT_EQ(parse_environment(to_string(environment)), environment);
    }
    EXPECT_FALSE(parse_environment("Demo"));
}
