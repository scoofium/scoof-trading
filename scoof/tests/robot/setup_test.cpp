// The setup the live robot and its backtest share: the plan made of the options, its risk
// limits, and a node set up to trade it, here a backtest's on a simulated venue, with the
// instrument the backtest makes of its options.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "model/bar/AggregationSource.h"
#include "model/bar/Bar.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "scoof/backtest_robot/BacktestOptions.h"
#include "scoof/backtest_robot/BacktestRunner.h"
#include "scoof/backtest_robot/BacktestVenue.h"
#include "scoof/report/RecordingReporter.h"
#include "scoof/report/ReportLevel.h"
#include "scoof/robot/Setup.h"
#include "scoof/robot/StrategyOptions.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"

namespace {
    using scoof::Price;
    using scoof::Quantity;
    using scoof::robot::BacktestOptions;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::StrategyOptions;
    using scoof::robot::plan_of;
    using Backtest = scoof::sim::Backtest<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using SimVenue = scoof::sim::SimVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using namespace std::chrono_literals;

    constexpr std::string_view PERP = "SOLUSDT-PERP.BINANCE";

    // A trade of PERP a minute, at each of `prices`, in cents: one bar of its own each, closed
    // by the next minute's trade.
    std::vector<Backtest::Data> a_trade_a_minute(const std::vector<std::int64_t>& prices) {
        std::vector<Backtest::Data> out;
        for (std::size_t i = 0; i < prices.size(); ++i) {
            const auto at = std::chrono::minutes(i) + 1s;
            out.emplace_back(*scoof::TradeTick::from(*scoof::InstrumentId::from(PERP), Price<>(prices[i], 2), Quantity<>(1000, 3), scoof::AggressorSide::Buyer,
                                                     std::to_string(i), at, at));
        }
        return out;
    }
}

namespace {
    // `options` with EmaCross's periods given.
    StrategyOptions with_periods(StrategyOptions options, const std::string_view fast, const std::string_view slow) {
        options.params.set("fast", fast);
        options.params.set("slow", slow);
        return options;
    }
}

TEST(RobotSetupTest, ThePlanIsMadeOfTheOptions) {
    const auto plan = plan_of({}, PERP);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(plan->instrument.value(), PERP);
    EXPECT_EQ(plan->qty, Quantity<>(1, 3));
    EXPECT_EQ(plan->bars, "1-MINUTE");
    EXPECT_EQ(plan->bar_source, scoof::AggregationSource::Internal);
    ASSERT_NE(plan->strategy, nullptr);
    EXPECT_EQ(plan->strategy->name, "emacross"); // the registry's first
    EXPECT_TRUE(plan->params.given().empty());
    EXPECT_EQ(plan->strategy->value(plan->params, "slow"), "21"); // at its fallback

    const auto asked = plan_of(with_periods({.instrument = "BTC-USDT-SWAP.OKX", .qty = "0.25", .bars = "5-MINUTE", .venue_bars = true}, "2", "3"), PERP);
    ASSERT_TRUE(asked) << asked.error().detail;
    EXPECT_EQ(asked->instrument.value(), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(asked->qty, Quantity<>(25, 2));
    EXPECT_EQ(asked->bar_source, scoof::AggregationSource::External);
    EXPECT_EQ(asked->strategy->value(asked->params, "slow"), "3");
}

TEST(RobotSetupTest, WhatCannotBeTradedIsSaid) {
    EXPECT_EQ(plan_of({.instrument = "nowhere"}, PERP).error().detail, "nowhere is no instrument id");
    EXPECT_EQ(plan_of({.qty = "0"}, PERP).error().detail, "0 is no quantity");
    EXPECT_EQ(plan_of({.qty = "lots"}, PERP).error().detail, "lots is no quantity");
    EXPECT_EQ(plan_of(with_periods({}, "5", "5"), PERP).error().detail, "the slow period, 5, must be longer than the fast one, 5");
    EXPECT_EQ(plan_of({.instrument = "nowhere"}, PERP).error().errc, scoof::robot::OptionErrc::invalid_value);
    EXPECT_EQ(plan_of(with_periods({}, "5", "5"), PERP).error().errc, scoof::robot::OptionErrc::conflict);
}

TEST(RobotSetupTest, TheLimitsAreOfTheStrategysSize) {
    const auto plan = plan_of({.qty = "0.5"}, PERP);
    ASSERT_TRUE(plan);
    const scoof::RiskConfig risk = scoof::robot::risk_limits(*plan);
    EXPECT_EQ(risk.limits.max_position_quantity, Quantity<>(5, 1));
    EXPECT_EQ(risk.limits.max_order_quantity, Quantity<>(10, 1)); // enough to flip the position
    EXPECT_EQ(risk.limits.max_open_orders, 2u);
    ASSERT_TRUE(risk.submit_rate);
    EXPECT_EQ(risk.submit_rate->count, 10u);
}

TEST(RobotSetupTest, TheBacktestsInstrumentIsAPerpetualOfItsOptions) {
    const auto plan = plan_of({}, PERP);
    ASSERT_TRUE(plan);
    const auto instruments = scoof::robot::backtest_instruments(*plan, {});
    ASSERT_TRUE(instruments) << instruments.error().detail;
    const scoof::Instrument* instrument = instruments->find(PERP);
    ASSERT_NE(instrument, nullptr);
    EXPECT_EQ(scoof::spec_of(*instrument).price_precision(), 2);
    EXPECT_EQ(scoof::spec_of(*instrument).size_precision(), 3);
    const auto* perpetual = std::get_if<scoof::CryptoPerpetual>(instrument);
    ASSERT_NE(perpetual, nullptr);
    EXPECT_EQ(perpetual->base_currency().symbol(), "SOL");
    EXPECT_EQ(perpetual->settlement_currency().symbol(), "USDT");

    // A symbol that does not hold the quote currency needs its base given.
    BacktestOptions euro;
    euro.quote = "EUR";
    EXPECT_EQ(scoof::robot::backtest_instruments(*plan, euro).error().errc, scoof::robot::InstrumentsErrc::invalid_currency);
    euro.base = "SOL";
    EXPECT_TRUE(scoof::robot::backtest_instruments(*plan, euro));

    BacktestOptions fine;
    fine.price_precision = 12;
    EXPECT_EQ(scoof::robot::backtest_instruments(*plan, fine).error().errc, scoof::robot::InstrumentsErrc::invalid_precision);
}

TEST(RobotSetupTest, ANodeSetUpTradesThePlanWithinItsLimits) {
    const StrategyOptions options = with_periods({.qty = "0.5"}, "2", "3");
    RecordingReporter said;
    const auto plan = plan_of(options, PERP);
    ASSERT_TRUE(plan) << plan.error().detail;
    auto instruments = scoof::robot::backtest_instruments(*plan, {});
    ASSERT_TRUE(instruments) << instruments.error().detail;

    Backtest backtest(std::move(*instruments), {.risk = scoof::robot::risk_limits(*plan)});
    SimVenue venue(backtest, "BINANCE");
    ASSERT_TRUE(scoof::robot::set_up(backtest.node(), venue, *plan, said));
    ASSERT_NE(venue.exchange(), nullptr);

    // Rising, so that the fast average is above the slow once both are warm; then falling, so
    // that it crosses below.
    backtest.add_data(a_trade_a_minute({10000, 10100, 10200, 10300, 10200, 9900, 9600, 9300, 9000}));
    const auto result = backtest.run();

    // Long 0.5, flipped to short with an order of 1.0, the most the limits allow, and closed
    // on stopping: all within the limits, so nothing denied.
    ASSERT_EQ(result.fills.size(), 3u);
    EXPECT_EQ(result.fills[0].side, scoof::OrderSide::Buy);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(500, 3));
    EXPECT_EQ(result.fills[1].side, scoof::OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_quantity, Quantity<>(1000, 3));
    EXPECT_EQ(result.fills[2].side, scoof::OrderSide::Buy);
    ASSERT_TRUE(result.risk);
    EXPECT_EQ(result.risk->checked, 3u);
    EXPECT_EQ(result.risk->denied, 0u);
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_EQ(result.positions[0].side(), scoof::PositionSide::Flat);

    // The strategy spoke to the reporter it was set up with: a detail a bar once warm, and its
    // trades as information.
    EXPECT_FALSE(said.lines(ReportLevel::detail).empty());
    EXPECT_TRUE(said.said(ReportLevel::info, "buying 0.500 to go long"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(RobotSetupTest, AVenueThatRefusesIsSaidAndNoStrategyAdded) {
    RecordingReporter said;
    const auto plan = plan_of({}, PERP);
    ASSERT_TRUE(plan);
    auto instruments = scoof::robot::backtest_instruments(*plan, {});
    ASSERT_TRUE(instruments);
    Backtest backtest(std::move(*instruments));
    SimVenue elsewhere(backtest, "OKX");
    const auto refused = scoof::robot::set_up(backtest.node(), elsewhere, *plan, said);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::unknown_instrument); // the venue's own error, passed on
    EXPECT_TRUE(backtest.run().fills.empty());
    EXPECT_TRUE(said.lines().empty());
}

namespace {
    // A venue whose saved response is an instrument id a line, each a perpetual at tenths and
    // thousandths; "garbage" is not one of its responses.
    std::expected<void, scoof::robot::InstrumentsError> read_lines(const scoof::InstrumentId&, const std::span<const std::string_view> responses, scoof::Instruments& instruments) {
        const auto usdt = *scoof::Currency::from(8, "USDT");
        for (const std::string_view response: responses) {
            if (response == "garbage") {
                return std::unexpected(scoof::robot::InstrumentsError{scoof::robot::InstrumentsErrc::invalid_response, "not an instrument list"});
            }
            const auto spec = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from(response), Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3));
            instruments.add(scoof::Instrument(*scoof::CryptoPerpetual::from(spec, *scoof::Currency::from(8, "BTC"), usdt, usdt, false)));
        }
        return {};
    }

    const std::array VENUES{scoof::robot::BacktestVenue{.venue = "BYBIT", .read = read_lines}};
}

TEST(RobotSetupTest, SavedInstrumentsAreReadByTheInstrumentsVenue) {
    const auto plan = plan_of({.instrument = "BTCUSDT-LINEAR.BYBIT"}, PERP);
    ASSERT_TRUE(plan);
    const std::array<std::string_view, 2> responses{"ETHUSDT-LINEAR.BYBIT", "BTCUSDT-LINEAR.BYBIT"};
    const auto instruments = scoof::robot::saved_instruments(*plan, responses, VENUES);
    ASSERT_TRUE(instruments) << instruments.error().detail;
    const scoof::Instrument* instrument = instruments->find("BTCUSDT-LINEAR.BYBIT");
    ASSERT_NE(instrument, nullptr);
    EXPECT_EQ(scoof::spec_of(*instrument).price_precision(), 1); // the venue's, not the options'
}

TEST(RobotSetupTest, SavedInstrumentsThatCannotBeUsedAreSaid) {
    const auto plan = plan_of({.instrument = "BTCUSDT-LINEAR.BYBIT"}, PERP);
    ASSERT_TRUE(plan);

    const std::array<std::string_view, 1> other{"ETHUSDT-LINEAR.BYBIT"};
    const auto missing = scoof::robot::saved_instruments(*plan, other, VENUES);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().errc, scoof::robot::InstrumentsErrc::not_listed);
    EXPECT_NE(missing.error().detail.find("BTCUSDT-LINEAR.BYBIT is not among the saved instruments of BYBIT"), std::string::npos);

    const std::array<std::string_view, 1> garbage{"garbage"};
    const auto unread = scoof::robot::saved_instruments(*plan, garbage, VENUES);
    ASSERT_FALSE(unread);
    EXPECT_EQ(unread.error().errc, scoof::robot::InstrumentsErrc::invalid_response);
    EXPECT_EQ(unread.error().detail, "the saved instruments of BYBIT: not an instrument list");

    // The default instrument is Binance's, whose lists this venue list does not read.
    const auto binance = plan_of({}, PERP);
    ASSERT_TRUE(binance);
    EXPECT_EQ(scoof::robot::saved_instruments(*binance, other, VENUES).error().errc, scoof::robot::InstrumentsErrc::unknown_venue);
}
