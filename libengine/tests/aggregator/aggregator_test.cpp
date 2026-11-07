// Tests for the bar infrastructure: instrument ids, bar specifications and types, bars, the bar
// builder, and the aggregators that build bars from quotes and trades.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "engine/aggregator/BarAggregatorFactory.h"
#include "engine/aggregator/BarBuilder.h"
#include "engine/data/DataEngine.h"
#include "model/bar/Bar.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/BarType.h"
#include "model/domain/InstrumentId.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using namespace std::chrono_literals;
    using std::chrono::milliseconds;
    using scoof::AggregationSource;
    using scoof::AggressorSide;
    using scoof::Bar;
    using scoof::BarAggregation;
    using scoof::BarAggregator;
    using scoof::BarBuilder;
    using scoof::BarSpecification;
    using scoof::BarType;
    using scoof::InstrumentId;
    using scoof::Price;
    using scoof::PriceType;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;

    constexpr std::uint8_t PRICE_PRECISION = 2;
    constexpr std::uint8_t SIZE_PRECISION = 3;

    const InstrumentId BTCUSDT = *InstrumentId::from("BTCUSDT-PERP.BINANCE");
    const InstrumentId ETHUSDT = *InstrumentId::from("ETHUSDT-PERP.BINANCE");

    Price<> price(const std::int64_t raw) {
        return Price<>(raw, PRICE_PRECISION);
    }

    Quantity<> size(const std::uint64_t raw) {
        return Quantity<>(raw, SIZE_PRECISION);
    }

    BarType internal(const std::string_view spec, const InstrumentId& instrument = BTCUSDT) {
        return BarType(instrument, *BarSpecification::from(spec), AggregationSource::Internal);
    }

    TradeTick trade(const std::int64_t price_raw, const std::uint64_t size_raw, const milliseconds ts, const InstrumentId& instrument = BTCUSDT) {
        return *TradeTick::from(instrument, price(price_raw), size(size_raw), AggressorSide::Buyer, "1", ts, ts);
    }

    QuoteTick quote(const std::int64_t bid, const std::int64_t ask, const std::uint64_t bid_size, const std::uint64_t ask_size, const milliseconds ts) {
        return QuoteTick::from(BTCUSDT, scoof::Price<>(bid, PRICE_PRECISION), scoof::Price<>(ask, PRICE_PRECISION), scoof::Quantity<>(bid_size, SIZE_PRECISION), scoof::Quantity<>(ask_size, SIZE_PRECISION), ts, ts).value();
    }

    // An aggregator for `bar_type` collecting the bars it closes.
    struct Collector {
        explicit Collector(const BarType& bar_type, const scoof::TimeBarOptions options = {}):
            aggregator(scoof::make_bar_aggregator(bar_type, PRICE_PRECISION, SIZE_PRECISION, [this](const Bar& bar) { bars.push_back(bar); }, options)) {}

        std::vector<Bar> bars;
        std::unique_ptr<BarAggregator> aggregator;
    };

    // The open, high, low and close raw values of a bar, and its volume.
    struct Ohlcv {
        std::int64_t open, high, low, close;
        std::uint64_t volume;

        friend bool operator==(const Ohlcv&, const Ohlcv&) = default;
    };

    Ohlcv ohlcv(const Bar& bar) {
        return {bar.open().raw(), bar.high().raw(), bar.low().raw(), bar.close().raw(), bar.volume().raw()};
    }

    void PrintTo(const Ohlcv& v, std::ostream* os) {
        *os << "{" << v.open << ", " << v.high << ", " << v.low << ", " << v.close << ", " << v.volume << "}";
    }
}

TEST(InstrumentId, ParsesSymbolAndVenue) {
    EXPECT_EQ(BTCUSDT.symbol(), "BTCUSDT-PERP");
    EXPECT_EQ(BTCUSDT.venue(), "BINANCE");
    EXPECT_EQ(BTCUSDT.value(), "BTCUSDT-PERP.BINANCE");
    // The venue follows the last dot.
    const auto dotted = InstrumentId::from("BRK.B.NYSE");
    ASSERT_TRUE(dotted.has_value());
    EXPECT_EQ(dotted->symbol(), "BRK.B");
    EXPECT_EQ(dotted->venue(), "NYSE");
    EXPECT_EQ(InstrumentId::from("BTCUSDT-PERP", "BINANCE"), BTCUSDT);
}

TEST(InstrumentId, RejectsMalformedIds) {
    EXPECT_FALSE(InstrumentId::from("BTCUSDT").has_value());
    EXPECT_FALSE(InstrumentId::from(".BINANCE").has_value());
    EXPECT_FALSE(InstrumentId::from("BTCUSDT.").has_value());
    EXPECT_FALSE(InstrumentId::from(std::string(40, 'A') + ".BINANCE").has_value()); // 48 characters
    EXPECT_FALSE(InstrumentId::from("BTC", "BIN.ANCE").has_value());
    EXPECT_FALSE(InstrumentId::from("", "BINANCE").has_value());
}

TEST(InstrumentId, HashesAndOrders) {
    const std::unordered_set<InstrumentId> ids{BTCUSDT, ETHUSDT, *InstrumentId::from("BTCUSDT-PERP.BINANCE")};
    EXPECT_EQ(ids.size(), 2u);
    EXPECT_LT(BTCUSDT, ETHUSDT);
}

TEST(BarSpecification, ParsesAndFormats) {
    const auto spec = BarSpecification::from("15-MINUTE-LAST");
    ASSERT_TRUE(spec.has_value());
    EXPECT_EQ(spec->step(), 15u);
    EXPECT_EQ(spec->aggregation(), BarAggregation::Minute);
    EXPECT_EQ(spec->price_type(), PriceType::Last);
    EXPECT_TRUE(spec->is_time_aggregated());
    EXPECT_EQ(spec->interval(), 15min);
    EXPECT_EQ(spec->to_string(), "15-MINUTE-LAST");

    for (const std::string_view text: {"100-TICK-MID", "1000000-VALUE-LAST", "5-VOLUME-BID", "250-MILLISECOND-ASK", "1-DAY-LAST", "4-HOUR-MID", "30-SECOND-LAST"}) {
        ASSERT_TRUE(BarSpecification::from(text).has_value()) << text;
        EXPECT_EQ(BarSpecification::from(text)->to_string(), text);
    }
    EXPECT_FALSE(BarSpecification::from("100-TICK-MID")->is_time_aggregated());
    EXPECT_EQ(BarSpecification::from("1-DAY-LAST")->interval(), 24h);
}

TEST(BarSpecification, RejectsMalformedSpecifications) {
    for (const std::string_view text: {"", "1-MINUTE", "0-MINUTE-LAST", "-1-MINUTE-LAST", "+1-MINUTE-LAST", "1-MINUTES-LAST", "1-MINUTE-LAST-", "1-minute-last", "x-MINUTE-LAST", "1--LAST", "1-MINUTE-LAST-EXTERNAL", "18446744073709551616-TICK-LAST"}) {
        EXPECT_FALSE(BarSpecification::from(text).has_value()) << text;
    }
    // A span too long to count in milliseconds.
    EXPECT_FALSE(BarSpecification::from(std::numeric_limits<std::uint64_t>::max() / 1000, BarAggregation::Day, PriceType::Last).has_value());
    EXPECT_TRUE(BarSpecification::from(std::numeric_limits<std::uint64_t>::max(), BarAggregation::Tick, PriceType::Last).has_value());
}

TEST(BarType, ParsesAndFormats) {
    const auto type = BarType::from("BTCUSDT-PERP.BINANCE-1-MINUTE-LAST-EXTERNAL");
    ASSERT_TRUE(type.has_value());
    EXPECT_EQ(type->instrument_id(), BTCUSDT); // whose own '-' is not taken for a field
    EXPECT_EQ(type->spec(), *BarSpecification::from("1-MINUTE-LAST"));
    EXPECT_EQ(type->source(), AggregationSource::External);
    EXPECT_EQ(type->to_string(), "BTCUSDT-PERP.BINANCE-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(internal("100-TICK-MID").to_string(), "BTCUSDT-PERP.BINANCE-100-TICK-MID-INTERNAL");
    EXPECT_EQ(BarType::from(internal("100-TICK-MID").to_string()), internal("100-TICK-MID"));
}

TEST(BarType, RejectsMalformedTypes) {
    for (const std::string_view text: {"", "BTCUSDT.BINANCE", "BTCUSDT.BINANCE-1-MINUTE-LAST", "-1-MINUTE-LAST-EXTERNAL", "BTCUSDT-1-MINUTE-LAST-EXTERNAL", "BTCUSDT.BINANCE-1-MINUTE-LAST-SOMEWHERE", "BTCUSDT.BINANCE-0-MINUTE-LAST-EXTERNAL", "---", "----"}) {
        EXPECT_FALSE(BarType::from(text).has_value()) << text;
    }
}

TEST(BarType, HashesByAllFields) {
    const std::unordered_set<BarType> types{internal("1-MINUTE-LAST"), internal("1-MINUTE-MID"), internal("5-MINUTE-LAST"), internal("1-MINUTE-LAST", ETHUSDT),
                                            BarType(BTCUSDT, *BarSpecification::from("1-MINUTE-LAST")), internal("1-MINUTE-LAST")};
    EXPECT_EQ(types.size(), 5u);
}

TEST(Bar, ValidatesItsPrices) {
    const auto type = internal("1-MINUTE-LAST");
    EXPECT_TRUE(Bar::from(type, price(100), price(110), price(90), price(105), size(1), 1ms, 1ms).has_value());
    EXPECT_TRUE(Bar::from(type, price(100), price(100), price(100), price(100), size(0), 1ms, 1ms).has_value());
    EXPECT_FALSE(Bar::from(type, price(100), price(95), price(90), price(105), size(1), 1ms, 1ms).has_value());  // high below close
    EXPECT_FALSE(Bar::from(type, price(100), price(110), price(101), price(105), size(1), 1ms, 1ms).has_value()); // low above open
    EXPECT_FALSE(Bar::from(type, price(100), price(110), price(90), Price<>(105, 3), size(1), 1ms, 1ms).has_value()); // mixed precisions
}

TEST(BarBuilder, AccumulatesAndStartsTheNextBar) {
    BarBuilder builder(internal("1-MINUTE-LAST"), PRICE_PRECISION, SIZE_PRECISION);
    EXPECT_FALSE(builder.build(1ms, 1ms).has_value()); // no update yet, so no close to build on

    builder.update(price(100), size(1));
    builder.update(price(120), size(2));
    builder.update(price(-10), size(3));
    builder.update(price(110), size(4));
    EXPECT_EQ(builder.count(), 4u);
    const auto bar = builder.build(60s, 61s);
    ASSERT_TRUE(bar.has_value());
    EXPECT_EQ(ohlcv(*bar), (Ohlcv{100, 120, -10, 110, 10}));
    EXPECT_EQ(bar->ts_venue(), 60s);
    EXPECT_EQ(bar->ts_local(), 61s);
    EXPECT_EQ(builder.count(), 0u);

    // A span without updates: flat at the last close, of no volume.
    EXPECT_EQ(ohlcv(*builder.build(120s, 120s)), (Ohlcv{110, 110, 110, 110, 0}));

    builder.update(price(130), size(5));
    EXPECT_EQ(ohlcv(*builder.build(180s, 180s)), (Ohlcv{130, 130, 130, 130, 5}));

    builder.reset();
    EXPECT_FALSE(builder.build(240s, 240s).has_value());
}

TEST(BarAggregator, RejectsWhatItCannotBuildFrom) {
    EXPECT_EQ(scoof::make_bar_aggregator(BarType(BTCUSDT, *BarSpecification::from("1-MINUTE-LAST")), 2, 3, [](const Bar&) {}), nullptr); // External
    EXPECT_EQ(scoof::make_bar_aggregator(internal("1-MINUTE-MID"), 254, 3, [](const Bar&) {}), nullptr); // no room for the mid's digit
    EXPECT_EQ(scoof::make_bar_aggregator(internal("100000000000000000-VOLUME-LAST"), 2, 3, [](const Bar&) {}), nullptr); // 1e20 raw
    EXPECT_EQ(scoof::make_bar_aggregator(internal("1000000000-VALUE-LAST"), 2, 8, [](const Bar&) {}), nullptr); // 1e19 raw
    EXPECT_NE(scoof::make_bar_aggregator(internal("100000000-VALUE-LAST"), 2, 8, [](const Bar&) {}), nullptr);
}

TEST(BarAggregator, TakesOnlyItsInstrumentPriceTypeAndPrecisions) {
    Collector last(internal("1-TICK-LAST"));
    EXPECT_TRUE(last.aggregator->handle_trade(trade(100, 1, 1ms)));
    EXPECT_FALSE(last.aggregator->handle_trade(trade(100, 1, 1ms, ETHUSDT)));
    EXPECT_FALSE(last.aggregator->handle_quote(quote(100, 101, 1, 1, 1ms))); // follows trades
    const auto other_precision = *TradeTick::from(BTCUSDT, Price<>(100, 4), size(1), AggressorSide::Seller, "2", 1ms, 1ms);
    EXPECT_FALSE(last.aggregator->handle_trade(other_precision));
    EXPECT_EQ(last.bars.size(), 1u);

    Collector bid(internal("1-TICK-BID"));
    EXPECT_FALSE(bid.aggregator->handle_trade(trade(100, 1, 1ms))); // follows quotes
    EXPECT_TRUE(bid.aggregator->handle_quote(quote(100, 101, 1, 1, 1ms)));
}

TEST(BarAggregator, FollowsTheBidAskOrMidOfQuotes) {
    Collector bid(internal("1-TICK-BID"));
    Collector ask(internal("1-TICK-ASK"));
    Collector mid(internal("1-TICK-MID"));
    const auto q = quote(10000, 10001, 4000, 1001, 5ms);
    bid.aggregator->handle_quote(q);
    ask.aggregator->handle_quote(q);
    mid.aggregator->handle_quote(q);

    EXPECT_EQ(bid.bars.at(0).close(), price(10000));
    EXPECT_EQ(bid.bars.at(0).volume(), size(4000));
    EXPECT_EQ(ask.bars.at(0).close(), price(10001));
    EXPECT_EQ(ask.bars.at(0).volume(), size(1001));
    // Exact one digit finer: 100.005; the size the mean, rounded half up.
    EXPECT_EQ(mid.bars.at(0).close(), Price<>(100005, PRICE_PRECISION + 1));
    EXPECT_EQ(mid.bars.at(0).volume(), size(2501));
}

TEST(TickBarAggregator, ClosesEveryStepUpdates) {
    Collector c(internal("3-TICK-LAST"));
    for (int i = 1; i <= 7; ++i) {
        c.aggregator->handle_trade(trade(100 + i, 10, milliseconds(i)));
    }
    ASSERT_EQ(c.bars.size(), 2u);
    EXPECT_EQ(ohlcv(c.bars[0]), (Ohlcv{101, 103, 101, 103, 30}));
    EXPECT_EQ(ohlcv(c.bars[1]), (Ohlcv{104, 106, 104, 106, 30}));
    EXPECT_EQ(c.bars[0].ts_venue(), 3ms); // the last update's time
    EXPECT_EQ(c.bars[1].ts_venue(), 6ms);
    EXPECT_EQ(c.bars[0].bar_type(), internal("3-TICK-LAST"));
}

TEST(VolumeBarAggregator, ClosesEveryStepTradedAndSplitsLargeTrades) {
    Collector c(internal("2-VOLUME-LAST")); // 2.000 units: 2000 raw at size precision 3
    c.aggregator->handle_trade(trade(100, 1500, 1ms));
    EXPECT_TRUE(c.bars.empty());
    c.aggregator->handle_trade(trade(101, 500, 2ms)); // exactly fills it
    ASSERT_EQ(c.bars.size(), 1u);
    EXPECT_EQ(ohlcv(c.bars[0]), (Ohlcv{100, 101, 100, 101, 2000}));

    // 5.000 units at once: two full bars, and 1.000 left in the next.
    c.aggregator->handle_trade(trade(102, 5000, 3ms));
    ASSERT_EQ(c.bars.size(), 3u);
    EXPECT_EQ(ohlcv(c.bars[1]), (Ohlcv{102, 102, 102, 102, 2000}));
    EXPECT_EQ(ohlcv(c.bars[2]), (Ohlcv{102, 102, 102, 102, 2000}));
    c.aggregator->handle_trade(trade(103, 1000, 4ms));
    ASSERT_EQ(c.bars.size(), 4u);
    EXPECT_EQ(ohlcv(c.bars[3]), (Ohlcv{102, 103, 102, 103, 2000}));

    // A trade of no size moves the price without filling the bar.
    c.aggregator->handle_trade(trade(90, 0, 5ms));
    EXPECT_EQ(c.bars.size(), 4u);
}

TEST(ValueBarAggregator, ClosesEveryStepOfValueAndSplitsLargeTrades) {
    // 1000 units of the quote currency: 1000 * 10^(2 + 3) raw.
    Collector c(internal("1000-VALUE-LAST"));
    c.aggregator->handle_trade(trade(10000, 6000, 1ms)); // 100.00 * 6.000 = 600
    EXPECT_TRUE(c.bars.empty());
    c.aggregator->handle_trade(trade(10000, 4000, 2ms)); // 400 more: exactly 1000
    ASSERT_EQ(c.bars.size(), 1u);
    EXPECT_EQ(c.bars[0].volume(), size(10000));

    // 25.000 at 100.00 = 2500: two bars of 10.000 each, and 5.000 left.
    c.aggregator->handle_trade(trade(10000, 25000, 3ms));
    ASSERT_EQ(c.bars.size(), 3u);
    EXPECT_EQ(c.bars[1].volume(), size(10000));
    EXPECT_EQ(c.bars[2].volume(), size(10000));
    c.aggregator->handle_trade(trade(10000, 5000, 4ms));
    ASSERT_EQ(c.bars.size(), 4u);
    EXPECT_EQ(c.bars[3].volume(), size(10000));
}

TEST(ValueBarAggregator, TakesTheLeastSizeThatReachesTheValue) {
    // At 300.00, 1000 takes 3.334 (1000.2), not 3.333 (999.9).
    Collector c(internal("1000-VALUE-LAST"));
    c.aggregator->handle_trade(trade(30000, 10000, 1ms));
    ASSERT_EQ(c.bars.size(), 2u);
    EXPECT_EQ(c.bars[0].volume(), size(3334));
    EXPECT_EQ(c.bars[1].volume(), size(3334));
}

TEST(ValueBarAggregator, CountsNegativePricesByMagnitudeAndSkipsZero) {
    Collector c(internal("10-VALUE-LAST"));
    c.aggregator->handle_trade(trade(-500, 2000, 1ms)); // |-5.00| * 2.000 = 10
    ASSERT_EQ(c.bars.size(), 1u);
    EXPECT_EQ(c.bars[0].close(), price(-500));
    c.aggregator->handle_trade(trade(0, 1'000'000, 2ms)); // worth nothing
    EXPECT_EQ(c.bars.size(), 1u);
}

TEST(TimeBarAggregator, ClosesSpansAlignedToTheEpoch) {
    Collector c(internal("1-MINUTE-LAST"));
    c.aggregator->handle_trade(trade(100, 1, 61s));
    c.aggregator->handle_trade(trade(105, 1, 90s));
    c.aggregator->handle_trade(trade(95, 1, 119'999ms));
    EXPECT_TRUE(c.bars.empty());
    c.aggregator->handle_trade(trade(110, 1, 120s)); // at the end: closes it, opens the next
    ASSERT_EQ(c.bars.size(), 1u);
    EXPECT_EQ(ohlcv(c.bars[0]), (Ohlcv{100, 105, 95, 95, 3}));
    EXPECT_EQ(c.bars[0].ts_venue(), 120s); // stamped with the end of its span
    EXPECT_EQ(c.bars[0].ts_local(), 120s);  // made when the closing update arrived
}

TEST(TimeBarAggregator, OnTimeClosesWithoutAnUpdate) {
    Collector c(internal("1-MINUTE-LAST"));
    c.aggregator->on_time(1000s); // nothing open yet
    EXPECT_TRUE(c.bars.empty());
    c.aggregator->handle_trade(trade(100, 1, 61s));
    c.aggregator->on_time(119s);
    EXPECT_TRUE(c.bars.empty());
    c.aggregator->on_time(121s);
    ASSERT_EQ(c.bars.size(), 1u);
    EXPECT_EQ(c.bars[0].ts_venue(), 120s);
    EXPECT_EQ(c.bars[0].ts_local(), 121s);
}

TEST(TimeBarAggregator, BuildsFlatBarsForQuietSpans) {
    Collector c(internal("1-MINUTE-LAST"));
    c.aggregator->handle_trade(trade(100, 1, 61s));
    c.aggregator->handle_trade(trade(110, 2, 4min + 1s)); // spans ending at 2, 3 and 4 minutes close
    ASSERT_EQ(c.bars.size(), 3u);
    EXPECT_EQ(ohlcv(c.bars[0]), (Ohlcv{100, 100, 100, 100, 1}));
    EXPECT_EQ(ohlcv(c.bars[1]), (Ohlcv{100, 100, 100, 100, 0}));
    EXPECT_EQ(ohlcv(c.bars[2]), (Ohlcv{100, 100, 100, 100, 0}));
    EXPECT_EQ(c.bars[2].ts_venue(), 4min);
}

TEST(TimeBarAggregator, CanSkipQuietSpans) {
    Collector c(internal("1-MINUTE-LAST"), {.build_with_no_updates = false});
    c.aggregator->handle_trade(trade(100, 1, 61s));
    c.aggregator->handle_trade(trade(110, 2, 1000min + 1s)); // a long gap, jumped over
    ASSERT_EQ(c.bars.size(), 1u);
    EXPECT_EQ(c.bars[0].ts_venue(), 2min);
    c.aggregator->on_time(1001min);
    ASSERT_EQ(c.bars.size(), 2u);
    EXPECT_EQ(ohlcv(c.bars[1]), (Ohlcv{110, 110, 110, 110, 2}));
    EXPECT_EQ(c.bars[1].ts_venue(), 1001min);
}

TEST(TimeBarAggregator, IgnoresLateUpdates) {
    Collector c(internal("1-MINUTE-LAST"));
    c.aggregator->handle_trade(trade(100, 1, 61s));
    c.aggregator->handle_trade(trade(200, 1, 121s)); // closes the first span
    c.aggregator->handle_trade(trade(999, 1, 119s)); // belongs to the closed span
    c.aggregator->on_time(180s);
    ASSERT_EQ(c.bars.size(), 2u);
    EXPECT_EQ(ohlcv(c.bars[1]), (Ohlcv{200, 200, 200, 200, 1}));
}

TEST(TimeBarAggregator, AlignsDaysAndTimesBeforeTheEpoch) {
    Collector days(internal("1-DAY-LAST"));
    days.aggregator->handle_trade(trade(100, 1, 36h)); // midday of the second day
    days.aggregator->on_time(48h);
    ASSERT_EQ(days.bars.size(), 1u);
    EXPECT_EQ(days.bars[0].ts_venue(), 48h);

    Collector before(internal("1-SECOND-LAST"));
    before.aggregator->handle_trade(trade(100, 1, -1500ms)); // in the span [-2s, -1s)
    before.aggregator->on_time(-1s);
    ASSERT_EQ(before.bars.size(), 1u);
    EXPECT_EQ(before.bars[0].ts_venue(), -1s);
}

TEST(BarDataTraits, QuotesTradesAndBarsFlowThroughTheDataEngine) {
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    EXPECT_EQ(Engine::topic<QuoteTick>(BTCUSDT.value()), "data.quotes.BTCUSDT-PERP.BINANCE");
    EXPECT_EQ(Engine::topic<TradeTick>(BTCUSDT.value()), "data.trades.BTCUSDT-PERP.BINANCE");
    EXPECT_EQ(scoof::DataTraits<Bar>::key(*Bar::from(internal("1-MINUTE-LAST"), price(1), price(1), price(1), price(1), size(1), 1ms, 1ms)),
              "BTCUSDT-PERP.BINANCE-1-MINUTE-LAST-INTERNAL");
}
