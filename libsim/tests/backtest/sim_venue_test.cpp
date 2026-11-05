// Tests for SimVenue: that a backtest's node takes a simulated venue as it would a real one,
// through Venue::attach(), and what the venue refuses.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "engine/node/Venue.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::InstrumentId;
    using scoof::Money;
    using scoof::OrderSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::sim::test::BTC_PERPETUAL;
    using scoof::sim::test::btc;
    using scoof::sim::test::quote;
    using scoof::sim::test::usdt;
    using namespace std::chrono_literals;

    using Backtest = scoof::sim::Backtest<QuoteTick, TradeTick>;
    using SimVenue = scoof::sim::SimVenue<QuoteTick, TradeTick>;
    using Venue = scoof::Venue<QuoteTick, TradeTick>;

    // Buys 0.1 at the market on the first quote it sees.
    class BuyOnce final: public Backtest::Strategy {
    public:
        explicit BuyOnce(const Backtest::Context context):
            Strategy("buy-once", context) {}

    protected:
        void on_start() override {
            subscribe<QuoteTick>(BTC_PERPETUAL);
        }

        void on_quote(const QuoteTick&) override {
            if (!_bought) {
                _bought = true;
                static_cast<void>(market(btc(), OrderSide::Buy, Quantity<>(100, 3)));
            }
        }

    private:
        bool _bought = false;
    };

    // What sets a node up to trade `instruments` on `venue`, knowing neither which venue it is
    // nor what runs the node.
    bool set_up(Venue::Node& node, Venue& venue, const std::span<const InstrumentId> instruments) {
        if (!venue.attach(node, instruments)) {
            return false;
        }
        node.add_strategy(std::make_unique<BuyOnce>(node.context()));
        return true;
    }
}

TEST(SimVenueTest, ABacktestsNodeTradesOnItAsOnAnyVenue) {
    Backtest backtest(scoof::sim::test::instruments());
    SimVenue venue(backtest, "BYBIT", {.deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
    EXPECT_EQ(venue.exchange(), nullptr);

    ASSERT_TRUE(set_up(backtest.node(), venue, std::array{btc()}));
    ASSERT_NE(venue.exchange(), nullptr);
    EXPECT_EQ(backtest.node().clients_awaited(), 0u); // a simulated venue is ready at once

    backtest.add_data(std::vector<Backtest::Data>{quote(650000, 650005, 1s), quote(650010, 650015, 2s)});
    const auto result = backtest.run();

    // Bought at the first quote's ask: the venue was given the data to work the order against.
    ASSERT_EQ(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].last_price, Price<>(650005, 1));
    EXPECT_EQ(result.fills[0].ts_venue, 1s);
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].venue, "BYBIT");
    EXPECT_EQ(venue.exchange()->stats().fills, 1u);
}

TEST(SimVenueTest, RefusesWhatItCannotTrade) {
    Backtest backtest(scoof::sim::test::instruments());
    Backtest other(scoof::sim::test::instruments());
    SimVenue venue(backtest, "BYBIT");

    const auto elsewhere = venue.attach(backtest.node(), std::array{*InstrumentId::from("BTC-USDT-SWAP.OKX")});
    ASSERT_FALSE(elsewhere);
    EXPECT_EQ(elsewhere.error().errc, scoof::VenueErrc::unknown_instrument);
    EXPECT_NE(elsewhere.error().detail.find("no instrument of BYBIT"), std::string::npos);

    const auto unknown = venue.attach(backtest.node(), std::array{*InstrumentId::from("ETHUSDT-LINEAR.BYBIT")});
    ASSERT_FALSE(unknown);
    EXPECT_EQ(unknown.error().errc, scoof::VenueErrc::unknown_instrument);
    EXPECT_NE(unknown.error().detail.find("not among the backtest's instruments"), std::string::npos);

    const auto foreign = venue.attach(other.node(), std::array{btc()});
    ASSERT_FALSE(foreign);
    EXPECT_EQ(foreign.error().errc, scoof::VenueErrc::foreign_node);
    EXPECT_EQ(venue.exchange(), nullptr);

    ASSERT_TRUE(venue.attach(backtest.node(), std::array{btc()}));
    const auto again = venue.attach(backtest.node(), std::array{btc()});
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().errc, scoof::VenueErrc::already_attached);
}

TEST(SimVenueTest, TwoOfOneNameCannotBothAttach) {
    Backtest backtest(scoof::sim::test::instruments());
    SimVenue first(backtest, "BYBIT");
    SimVenue second(backtest, "BYBIT");
    ASSERT_TRUE(first.attach(backtest.node(), std::array{btc()}));
    const auto refused = second.attach(backtest.node(), std::array{btc()});
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::client_refused);
    EXPECT_EQ(second.exchange(), nullptr);
}
