// Bybit as a LiveNode's venue: what it takes, and what it refuses, without connecting.

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <span>
#include <string>
#include <string_view>

#include "connect/io/IOContext.h"
#include "live/bybit/BybitVenue.h"
#include "live/node/LiveNode.h"
#include "model/domain/Money.h"
#include "model/bar/Bar.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using scoof::live::Environment;
    using scoof::live::VenueSettings;
    using Node = scoof::live::LiveNode<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using Venue = scoof::live::Venue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using BybitVenue = scoof::live::bybit::BybitVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;

    const VenueSettings DEMO{.environment = Environment::demo, .credentials = {.key = "k", .secret = "s", .passphrase = "p"}};

    scoof::InstrumentId id(const std::string_view text) {
        return *scoof::InstrumentId::from(text);
    }

    // Configures `venue` with `settings`, then attaches it to `node`'s engines.
    [[nodiscard]]
    std::expected<void, scoof::VenueError> attach(Venue& venue, Node& node, const std::span<const scoof::InstrumentId> instruments, const VenueSettings& settings) {
        venue.configure(settings);
        return venue.attach(node.node(), instruments);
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
    const auto refused = attach(venue, node, std::array{id("BTCUSDT-LINEAR.BYBIT"), id("BTC-USDT-SWAP.OKX")}, DEMO);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::unknown_instrument);
    EXPECT_NE(refused.error().detail.find("no Bybit instrument"), std::string::npos);
    EXPECT_EQ(node.clients_awaited(), 0u);

    const std::array traded{id("BTCUSDT-LINEAR.BYBIT"), id("ETHUSDT-LINEAR.BYBIT"), id("BTCUSDT-SPOT.BYBIT")};
    ASSERT_TRUE(attach(venue, node, traded, DEMO));
    EXPECT_EQ(node.clients_awaited(), 2u); // market data and execution
    EXPECT_NE(venue.stats(), nullptr);
    const auto again = attach(venue, node, traded, DEMO);
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().errc, scoof::VenueErrc::already_attached);
}

TEST(BybitVenueTest, ItsReservesAreTheEnginesOfBybit) {
    const scoof::io::IOContext context;
    BybitVenue venue(context);
    EXPECT_EQ(venue.id(), "BYBIT");
    Node node(context);
    VenueSettings settings = DEMO;
    settings.reserves = {{.currency = "BTC", .amount = scoof::Money(5, 1)}};
    const std::array traded{id("BTCUSDT-SPOT.BYBIT")};
    ASSERT_TRUE(attach(venue, node, traded, settings));
    EXPECT_EQ(node.node().execution().reserve("BYBIT", "BTC"), scoof::Money(5, 1));

    BybitVenue other(context);
    Node refusing(context);
    settings.reserves = {{.currency = "BTC", .amount = scoof::Money(-5, 1)}};
    const auto refused = attach(other, refusing, traded, settings);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::unsupported);
    EXPECT_EQ(refusing.clients_awaited(), 0u);
}

TEST(BybitVenueTest, AttachesWithoutInstrumentsToLoadItsDefaultLists) {
    const scoof::io::IOContext context;
    BybitVenue venue(context);
    Node node(context);
    ASSERT_TRUE(attach(venue, node, std::span<const scoof::InstrumentId>{}, DEMO));
    EXPECT_EQ(node.clients_awaited(), 2u);
}

TEST(BybitVenueTest, MustBeConfiguredBeforeItAttaches) {
    const scoof::io::IOContext context;
    BybitVenue venue(context);
    Node node(context);
    const std::array traded{id("BTCUSDT-LINEAR.BYBIT")};
    const auto refused = venue.attach(node.node(), traded);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::not_configured);
    EXPECT_EQ(node.clients_awaited(), 0u);

    venue.configure(DEMO);
    EXPECT_TRUE(venue.attach(node.node(), traded));
}
