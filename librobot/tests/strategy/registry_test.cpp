// Tests for the strategy registry: that strategies are offered by name with options of their
// own, and that an argument reads the same whichever strategy is asked for.

#include <gtest/gtest.h>

#include <string>

#include "robot/strategy/StrategyFactory.h"
#include "robot/strategy/StrategyParam.h"
#include "robot/strategy/StrategyRegistry.h"
#include "robot/strategy/StrategyValues.h"
#include "support/test_strategies.h"

namespace {
    using scoof::robot::StrategyFactory;
    using scoof::robot::StrategyRegistry;
    using scoof::robot::StrategyValues;
    using scoof::robot::test::buy_and_hold_factory;
    using scoof::robot::test::idle_factory;
    using scoof::robot::test::two_strategies;
}

TEST(StrategyRegistryTest, OffersItsStrategiesByNameTheFirstByDefault) {
    const StrategyRegistry registry = two_strategies();
    ASSERT_NE(registry.first(), nullptr);
    EXPECT_EQ(registry.first()->name, "buyandhold");
    ASSERT_NE(registry.find("idle"), nullptr);
    EXPECT_EQ(registry.find("martingale"), nullptr);
    EXPECT_EQ(registry.names(), "buyandhold, idle");
    EXPECT_EQ(StrategyRegistry().first(), nullptr);

    StrategyRegistry again = two_strategies();
    EXPECT_FALSE(again.add(idle_factory())); // one of a name
}

TEST(StrategyRegistryTest, KnowsEveryStrategysOptionsAndWhichAreFlags) {
    const StrategyRegistry registry = two_strategies();
    ASSERT_NE(registry.param("lots"), nullptr);
    EXPECT_FALSE(registry.param("lots")->flag);
    ASSERT_NE(registry.param("venue-bars"), nullptr);
    EXPECT_TRUE(registry.param("venue-bars")->flag);
    ASSERT_NE(registry.param("pause"), nullptr); // another strategy's
    EXPECT_EQ(registry.param("venue"), nullptr);
}

TEST(StrategyRegistryTest, AnOptionCannotBeAFlagOfOneStrategyAndTakeAValueOfAnother) {
    StrategyRegistry registry = two_strategies();
    StrategyFactory clashing = idle_factory();
    clashing.name = "clashing";
    clashing.params = {{.name = "venue-bars", .fallback = "1", .help = "how many"}};
    EXPECT_FALSE(registry.add(clashing));
    EXPECT_EQ(registry.find("clashing"), nullptr);

    // The same option of the same kind is shared.
    StrategyFactory sharing = idle_factory();
    sharing.name = "sharing";
    sharing.params = {{.name = "lots", .fallback = "1", .help = "how many"}};
    EXPECT_TRUE(registry.add(sharing));
}

TEST(StrategyRegistryTest, ItsUsageListsEachStrategysOptions) {
    const std::string usage = two_strategies().usage();
    EXPECT_NE(usage.find("buyandhold: buys once and holds"), std::string::npos);
    EXPECT_NE(usage.find("--instrument ID  what it buys (default: the program's)"), std::string::npos);
    EXPECT_NE(usage.find("--lots VALUE  thousandths bought (default 500)"), std::string::npos);
    EXPECT_NE(usage.find("--venue-bars  needs the venue's bars"), std::string::npos);
    EXPECT_NE(usage.find("idle: does nothing"), std::string::npos);
}

TEST(StrategyFactoryTest, ResolvesTheOptionsNotGiven) {
    const StrategyFactory factory = buy_and_hold_factory();
    StrategyValues given;
    given.set("lots", "20");
    const StrategyValues resolved = factory.resolve(given, "BTC-PERP.SIM");
    EXPECT_EQ(*resolved.find("lots"), "20");                  // as given
    EXPECT_EQ(*resolved.find("label"), "hold");               // its fallback
    EXPECT_EQ(*resolved.find("venue-bars"), "false");         // a flag not given
    EXPECT_EQ(*resolved.find("instrument"), "BTC-PERP.SIM");  // the program's

    // A program with no instrument of its own leaves the option at its fallback.
    EXPECT_EQ(*factory.resolve({}, "").find("instrument"), "");
    given.set("instrument", "ETH-PERP.SIM");
    EXPECT_EQ(*factory.resolve(given, "BTC-PERP.SIM").find("instrument"), "ETH-PERP.SIM");

    EXPECT_NE(factory.param("label"), nullptr);
    EXPECT_EQ(factory.param("pause"), nullptr);
}
