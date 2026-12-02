// Binance as a LiveNode's venue: what it takes, and what it refuses, without connecting.

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <span>
#include <string_view>

#include "connect/io/IOContext.h"
#include "live/binance/BinanceVenue.h"
#include "live/node/LiveNode.h"
#include "model/bar/Bar.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using scoof::live::Environment;
    using scoof::live::VenueSettings;
    using Node = scoof::live::LiveNode<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using Venue = scoof::live::Venue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using BinanceVenue = scoof::live::binance::BinanceVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;

    const VenueSettings TESTNET{.environment = Environment::testnet, .credentials = {.key = "k", .secret = "s"}};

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

TEST(BinanceVenueTest, HasNoDemoAndTakesItsOwnInstrumentsOnly) {
    const scoof::io::IOContext context;
    BinanceVenue venue(context);
    EXPECT_EQ(venue.id(), "BINANCE");
    EXPECT_EQ(venue.key_variables().key, "BINANCE_API_KEY");
    EXPECT_EQ(venue.key_variables().secret, "BINANCE_API_SECRET");
    EXPECT_TRUE(venue.key_variables().passphrase.empty());
    EXPECT_TRUE(venue.supports(Environment::mainnet));
    EXPECT_TRUE(venue.supports(Environment::testnet));
    EXPECT_FALSE(venue.supports(Environment::demo));

    const std::array traded{id("BTCUSDT-LINEAR.BINANCE")};
    Node node(context);
    EXPECT_EQ(attach(venue, node, std::array{id("BTCUSDT-LINEAR.BYBIT")}, TESTNET).error().errc, scoof::VenueErrc::unknown_instrument);
    VenueSettings demo = TESTNET;
    demo.environment = Environment::demo;
    EXPECT_EQ(attach(venue, node, traded, demo).error().errc, scoof::VenueErrc::unsupported);
    EXPECT_EQ(node.clients_awaited(), 0u);
    EXPECT_EQ(venue.stats(), nullptr);

    ASSERT_TRUE(attach(venue, node, traded, TESTNET));
    EXPECT_EQ(node.clients_awaited(), 2u);
    EXPECT_NE(venue.stats(), nullptr);
    EXPECT_EQ(attach(venue, node, traded, TESTNET).error().errc, scoof::VenueErrc::already_attached);
}
