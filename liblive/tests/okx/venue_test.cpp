// OKX as a LiveNode's venue: what it takes, and what it refuses, without connecting.

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <span>
#include <string>
#include <string_view>

#include "connect/io/IOContext.h"
#include "live/node/LiveNode.h"
#include "live/okx/OkxVenue.h"
#include "model/bar/Bar.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using scoof::live::Environment;
    using scoof::live::VenueSettings;
    using scoof::live::okx::inst_type_of;
    using scoof::okx::InstType;
    using Node = scoof::live::LiveNode<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using Venue = scoof::live::Venue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using OkxVenue = scoof::live::okx::OkxVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;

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

TEST(OkxVenueTest, TellsAnInstrumentsTypeFromItsId) {
    EXPECT_EQ(inst_type_of("BTC-USDT"), InstType::Spot);
    EXPECT_EQ(inst_type_of("BTC-USDT-SWAP"), InstType::Swap);
    EXPECT_EQ(inst_type_of("BTC-USDT-250328"), InstType::Futures);
}

TEST(OkxVenueTest, HasNoTestnetAndCannotCancelForeignOrders) {
    const scoof::io::IOContext context;
    OkxVenue venue(context);
    EXPECT_EQ(venue.key_variables().passphrase, "OKX_API_PASSPHRASE");
    EXPECT_FALSE(venue.supports(Environment::testnet));
    EXPECT_TRUE(venue.supports(Environment::demo));

    const std::array traded{id("BTC-USDT-SWAP.OKX"), id("BTC-USDT.OKX")};
    Node node(context);
    EXPECT_EQ(attach(venue, node, std::array{id("BTCUSDT-LINEAR.BYBIT")}, DEMO).error().errc, scoof::VenueErrc::unknown_instrument);
    VenueSettings testnet = DEMO;
    testnet.environment = Environment::testnet;
    EXPECT_EQ(attach(venue, node, traded, testnet).error().errc, scoof::VenueErrc::unsupported);
    VenueSettings canceling = DEMO;
    canceling.cancel_foreign_orders = true;
    EXPECT_EQ(attach(venue, node, traded, canceling).error().errc, scoof::VenueErrc::unsupported);
    EXPECT_EQ(node.clients_awaited(), 0u);
    EXPECT_EQ(venue.stats(), nullptr);

    ASSERT_TRUE(attach(venue, node, traded, DEMO));
    EXPECT_EQ(node.clients_awaited(), 2u);
    EXPECT_NE(venue.stats(), nullptr);
}
