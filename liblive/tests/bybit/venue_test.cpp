// Bybit as a LiveNode's venue: what it takes, and what it refuses, without connecting.

#include <gtest/gtest.h>

#include <array>
#include <span>
#include <string>
#include <string_view>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "io/IOContext.h"
#include "live/LiveNode.h"
#include "live/bybit/BybitVenue.h"

namespace {
    using scoof::live::Environment;
    using scoof::live::VenueSettings;
    using Node = scoof::live::LiveNode<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using BybitVenue = scoof::live::bybit::BybitVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;

    const VenueSettings DEMO{.environment = Environment::demo, .credentials = {.key = "k", .secret = "s", .passphrase = "p"}};

    scoof::InstrumentId id(const std::string_view text) {
        return *scoof::InstrumentId::from(text);
    }
}

TEST(BybitVenueTest, AttachesBothClientsForItsInstruments) {
    const scoof::io::IOContext context;
    BybitVenue venue(context);
    EXPECT_EQ(venue.key_variables().key, "BYBIT_API_KEY");
    EXPECT_TRUE(venue.key_variables().passphrase.empty());
    EXPECT_TRUE(venue.supports(Environment::testnet));
    EXPECT_EQ(venue.stats(), nullptr);

    Node node(context);
    const auto refused = venue.attach(node, std::array{id("BTCUSDT-LINEAR.BYBIT"), id("BTC-USDT-SWAP.OKX")}, DEMO, {});
    ASSERT_FALSE(refused);
    EXPECT_NE(refused.error().find("no Bybit instrument"), std::string::npos);
    EXPECT_EQ(node.clients_awaited(), 0u);

    const std::array traded{id("BTCUSDT-LINEAR.BYBIT"), id("ETHUSDT-LINEAR.BYBIT"), id("BTCUSDT-SPOT.BYBIT")};
    ASSERT_TRUE(venue.attach(node, traded, DEMO, {}));
    EXPECT_EQ(node.clients_awaited(), 2u); // market data and execution
    EXPECT_NE(venue.stats(), nullptr);
    EXPECT_FALSE(venue.attach(node, traded, DEMO, {}));
}

TEST(BybitVenueTest, AttachesWithoutInstrumentsToLoadItsDefaultLists) {
    const scoof::io::IOContext context;
    BybitVenue venue(context);
    Node node(context);
    ASSERT_TRUE(venue.attach(node, std::span<const scoof::InstrumentId>{}, DEMO, {}));
    EXPECT_EQ(node.clients_awaited(), 2u);
}
