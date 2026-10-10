// The venues together: one LiveNode trades on several, each through its Venue.

#include <gtest/gtest.h>

#include <array>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "io/IOContext.h"
#include "live/LiveNode.h"
#include "live/Venue.h"
#include "live/bybit/BybitVenue.h"
#include "live/okx/OkxVenue.h"

namespace {
    using scoof::live::Environment;
    using scoof::live::VenueSettings;
    using Node = scoof::live::LiveNode<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using Venue = scoof::live::Venue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;

    const VenueSettings DEMO{.environment = Environment::demo, .credentials = {.key = "k", .secret = "s", .passphrase = "p"}};
}

TEST(VenuesTest, BothCanRunOnOneNode) {
    const scoof::io::IOContext context;
    scoof::live::bybit::BybitVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar> bybit(context);
    scoof::live::okx::OkxVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar> okx(context);
    Node node(context);
    Venue& first = bybit;
    Venue& second = okx;
    ASSERT_TRUE(first.attach(node, std::array{*scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT")}, DEMO, {}));
    ASSERT_TRUE(second.attach(node, std::array{*scoof::InstrumentId::from("BTC-USDT-SWAP.OKX")}, DEMO, {}));
    EXPECT_EQ(node.clients_awaited(), 4u);
}
