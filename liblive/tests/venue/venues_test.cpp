// The venues together: one LiveNode trades on several, each through its Venue.

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <span>
#include <string>

#include "connect/io/IOContext.h"
#include "live/binance/BinanceVenue.h"
#include "live/bybit/BybitVenue.h"
#include "live/node/LiveNode.h"
#include "live/okx/OkxVenue.h"
#include "live/venue/Venue.h"
#include "model/bar/Bar.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using scoof::live::Environment;
    using scoof::live::VenueSettings;
    using Node = scoof::live::LiveNode<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using Venue = scoof::live::Venue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;

    const VenueSettings DEMO{.environment = Environment::demo, .credentials = {.key = "k", .secret = "s", .passphrase = "p"}};

    // Configures `venue` with `settings`, then attaches it to `node`'s engines.
    [[nodiscard]]
    std::expected<void, scoof::VenueError> attach(Venue& venue, Node& node, const std::span<const scoof::InstrumentId> instruments, const VenueSettings& settings) {
        venue.configure(settings);
        return venue.attach(node.node(), instruments);
    }
}

TEST(VenuesTest, AllCanRunOnOneNode) {
    const scoof::io::IOContext context;
    scoof::live::bybit::BybitVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar> bybit(context);
    scoof::live::okx::OkxVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar> okx(context);
    scoof::live::binance::BinanceVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar> binance(context);
    Node node(context);
    Venue& first = bybit;
    Venue& second = okx;
    Venue& third = binance;
    ASSERT_TRUE(attach(first, node, std::array{*scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT")}, DEMO));
    ASSERT_TRUE(attach(second, node, std::array{*scoof::InstrumentId::from("BTC-USDT-SWAP.OKX")}, DEMO));
    // Binance has no demo, so its testnet.
    VenueSettings testnet = DEMO;
    testnet.environment = Environment::testnet;
    ASSERT_TRUE(attach(third, node, std::array{*scoof::InstrumentId::from("BTCUSDT-LINEAR.BINANCE")}, testnet));
    EXPECT_EQ(node.clients_awaited(), 6u);
}
