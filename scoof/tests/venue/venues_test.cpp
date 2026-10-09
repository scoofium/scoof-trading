// The venues the robot trades on: what each takes, and what it refuses, without connecting.

#include <gtest/gtest.h>

#include <string>

#include "io/IOContext.h"
#include "robot/Robot.h"
#include "venue/bybit/BybitVenue.h"
#include "venue/okx/OkxVenue.h"

namespace {
    using scoof::robot::Environment;
    using scoof::robot::VenueSettings;

    const VenueSettings DEMO{.environment = Environment::demo, .credentials = {.key = "k", .secret = "s", .passphrase = "p"}};

    scoof::InstrumentId id(const std::string_view text) {
        return *scoof::InstrumentId::from(text);
    }
}

TEST(BybitVenueTest, AttachesBothClientsForItsInstruments) {
    const scoof::io::IOContext context;
    scoof::robot::BybitVenue venue(context);
    EXPECT_EQ(venue.name(), "bybit");
    EXPECT_EQ(venue.key_variables().key, "BYBIT_API_KEY");
    EXPECT_TRUE(venue.key_variables().passphrase.empty());
    EXPECT_TRUE(venue.supports(Environment::testnet));
    ASSERT_TRUE(scoof::InstrumentId::from(venue.default_instrument()));
    EXPECT_EQ(venue.stats(), nullptr);

    scoof::robot::Node node(context);
    const auto refused = venue.attach(node, id("BTC-USDT-SWAP.OKX"), DEMO, {});
    ASSERT_FALSE(refused);
    EXPECT_NE(refused.error().find("no Bybit instrument"), std::string::npos);
    EXPECT_EQ(node.clients_awaited(), 0u);

    ASSERT_TRUE(venue.attach(node, id(venue.default_instrument()), DEMO, {}));
    EXPECT_EQ(node.clients_awaited(), 2u); // market data and execution
    EXPECT_NE(venue.stats(), nullptr);
    EXPECT_FALSE(venue.attach(node, id(venue.default_instrument()), DEMO, {}));
}

TEST(OkxVenueTest, HasNoTestnetAndCannotCancelForeignOrders) {
    const scoof::io::IOContext context;
    scoof::robot::OkxVenue venue(context);
    EXPECT_EQ(venue.name(), "okx");
    EXPECT_EQ(venue.key_variables().passphrase, "OKX_API_PASSPHRASE");
    EXPECT_FALSE(venue.supports(Environment::testnet));
    EXPECT_TRUE(venue.supports(Environment::demo));

    scoof::robot::Node node(context);
    EXPECT_FALSE(venue.attach(node, id("BTCUSDT-LINEAR.BYBIT"), DEMO, {}));
    VenueSettings testnet = DEMO;
    testnet.environment = Environment::testnet;
    EXPECT_FALSE(venue.attach(node, id(venue.default_instrument()), testnet, {}));
    VenueSettings canceling = DEMO;
    canceling.cancel_foreign_orders = true;
    EXPECT_FALSE(venue.attach(node, id(venue.default_instrument()), canceling, {}));
    EXPECT_EQ(node.clients_awaited(), 0u);

    ASSERT_TRUE(venue.attach(node, id(venue.default_instrument()), DEMO, {}));
    EXPECT_EQ(node.clients_awaited(), 2u);
}

TEST(VenuesTest, BothCanRunOnOneNode) {
    const scoof::io::IOContext context;
    scoof::robot::BybitVenue bybit(context);
    scoof::robot::OkxVenue okx(context);
    scoof::robot::Node node(context);
    ASSERT_TRUE(bybit.attach(node, id(bybit.default_instrument()), DEMO, {}));
    ASSERT_TRUE(okx.attach(node, id(okx.default_instrument()), DEMO, {}));
    EXPECT_EQ(node.clients_awaited(), 4u);
}
