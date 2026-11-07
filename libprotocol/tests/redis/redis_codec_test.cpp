#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/Money.h"
#include "model/funding/FundingRate.h"
#include "model/order/LiquiditySide.h"
#include "model/order/OrderSide.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "model/position/MarkedPosition.h"
#include "protocol/redis/Absent.h"
#include "protocol/redis/Codec.h"
#include "protocol/redis/FieldList.h"

namespace {
    using namespace std::chrono_literals;
    using scoof::Bar;
    using scoof::BarType;
    using scoof::BookSide;
    using scoof::FundingRate;
    using scoof::InstrumentId;
    using scoof::Money;
    using scoof::OrderBookDelta;
    using scoof::OrderBookDeltas;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::Rate;
    using scoof::TradeTick;
    using scoof::protocol::ParseErrc;
    using scoof::redis::FieldList;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT");

    template<typename T>
    std::vector<std::string> encoded(const T& value) {
        std::vector<std::string> parts;
        scoof::redis::encode(value, parts);
        return parts;
    }

    std::vector<std::string> encoded_position(const scoof::Position& position, const std::optional<Price<>> mark) {
        std::vector<std::string> parts;
        scoof::redis::encode(scoof::MarkedPosition(position, mark), parts, scoof::redis::Absent::empty);
        return parts;
    }

    // The value of the field `name` among `parts`, as the encoders wrote it.
    std::optional<std::string_view> value_of(const std::vector<std::string>& parts, const std::string_view name) {
        const FieldList fields(parts);
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (fields.name(i) == name) {
                return fields.value(i);
            }
        }
        return std::nullopt;
    }

    // `parts` with the value of `name` replaced, or the field left out for nothing.
    std::vector<std::string> with(std::vector<std::string> parts, const std::string_view name, const std::optional<std::string_view> value) {
        for (std::size_t i = 0; i + 1 < parts.size(); i += 2) {
            if (parts[i] == name) {
                if (value) {
                    parts[i + 1] = *value;
                } else {
                    parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(i), parts.begin() + static_cast<std::ptrdiff_t>(i) + 2);
                }
                break;
            }
        }
        return parts;
    }

    TradeTick trade() {
        return *TradeTick::from(BTC, Price<>(6700050, 2), Quantity<>(1200, 3), scoof::AggressorSide::Seller, "a1b2-c3", 1'700'000'000'123ms, 1'700'000'000'130ms);
    }

    QuoteTick quote() {
        return QuoteTick::from(BTC, scoof::Price<>(670000, 1), scoof::Price<>(670005, 1), scoof::Quantity<>(1500, 3), scoof::Quantity<>(20, 3), 1'700'000'000'000ms, 1'700'000'000'004ms).value();
    }

    FundingRate funding(const std::optional<Price<>> mark) {
        return FundingRate(BTC, Rate<>(-125, 6), 1'700'006'400'000ms, mark, 1'700'000'000'000ms, 1'700'000'000'002ms);
    }

    OrderBookDeltas book() {
        std::vector deltas{
            OrderBookDelta::clear(),
            OrderBookDelta::add(BookSide::Bid, Price<>(670000, 1), Quantity<>(1200, 3)),
            OrderBookDelta::update(BookSide::Ask, Price<>(670010, 1), Quantity<>(0, 3)),
            OrderBookDelta::remove(BookSide::Ask, Price<>(670020, 1)),
        };
        return *OrderBookDeltas::from(BTC, 1, 3, std::move(deltas), true, 42, 1'700'000'000'000ms, 1'700'000'000'001ms);
    }
}

TEST(RedisCodecTest, TradeRoundTrips) {
    const auto parts = encoded(trade());
    EXPECT_EQ(value_of(parts, "instrument"), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(value_of(parts, "price"), "67000.50"); // its precision, trailing zero and all
    EXPECT_EQ(value_of(parts, "size"), "1.200");
    EXPECT_EQ(value_of(parts, "aggressor"), "seller");
    EXPECT_EQ(value_of(parts, "ts_venue"), "1700000000123");

    const auto decoded = scoof::redis::decode<TradeTick>(FieldList(parts));
    ASSERT_TRUE(decoded) << to_string(decoded.error().errc) << " " << decoded.error().field;
    EXPECT_EQ(decoded->instrument_id(), BTC);
    EXPECT_EQ(decoded->price(), Price<>(6700050, 2));
    EXPECT_EQ(decoded->size(), Quantity<>(1200, 3));
    EXPECT_EQ(decoded->aggressor(), scoof::AggressorSide::Seller);
    EXPECT_EQ(decoded->trade_id(), "a1b2-c3");
    EXPECT_EQ(decoded->ts_venue(), 1'700'000'000'123ms);
    EXPECT_EQ(decoded->ts_local(), 1'700'000'000'130ms);
}

TEST(RedisCodecTest, QuoteRoundTrips) {
    const auto parts = encoded(quote());
    EXPECT_EQ(value_of(parts, "bid"), "67000.0");
    EXPECT_EQ(value_of(parts, "ask_size"), "0.020");

    const auto decoded = scoof::redis::decode<QuoteTick>(FieldList(parts));
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->instrument_id(), BTC);
    EXPECT_EQ(decoded->bid(), Price<>(670000, 1));
    EXPECT_EQ(decoded->ask(), Price<>(670005, 1));
    EXPECT_EQ(decoded->bid_size(), Quantity<>(1500, 3));
    EXPECT_EQ(decoded->ask_size(), Quantity<>(20, 3));
    EXPECT_EQ(decoded->ts_venue(), 1'700'000'000'000ms);
    EXPECT_EQ(decoded->ts_local(), 1'700'000'000'004ms);
}

TEST(RedisCodecTest, QuoteOfPricesAtTwoPrecisionsIsInvalid) {
    const auto parts = with(encoded(quote()), "ask", "67000.55");
    const auto decoded = scoof::redis::decode<QuoteTick>(FieldList(parts));
    ASSERT_FALSE(decoded);
    EXPECT_EQ(decoded.error().errc, ParseErrc::invalid_field);
    EXPECT_EQ(decoded.error().field, "ask");
}

TEST(RedisCodecTest, BarRoundTripsOfItsType) {
    const auto type = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    const auto bar = *Bar::from(type, Price<>(670000, 1), Price<>(670500, 1), Price<>(669800, 1), Price<>(670100, 1), Quantity<>(12345, 3), 1'700'000'060'000ms, 1'700'000'060'010ms);
    const auto parts = encoded(bar);
    EXPECT_EQ(value_of(parts, "bar_type"), "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");

    const auto decoded = scoof::redis::decode<Bar>(FieldList(parts), type);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(&decoded->bar_type(), &type);
    EXPECT_EQ(decoded->open(), Price<>(670000, 1));
    EXPECT_EQ(decoded->high(), Price<>(670500, 1));
    EXPECT_EQ(decoded->low(), Price<>(669800, 1));
    EXPECT_EQ(decoded->close(), Price<>(670100, 1));
    EXPECT_EQ(decoded->volume(), Quantity<>(12345, 3));
    EXPECT_EQ(decoded->ts_venue(), 1'700'000'060'000ms);

    const auto other = *BarType::from("BTCUSDT-LINEAR.BYBIT-5-MINUTE-LAST-EXTERNAL");
    const auto mismatched = scoof::redis::decode<Bar>(FieldList(parts), other);
    ASSERT_FALSE(mismatched);
    EXPECT_EQ(mismatched.error().field, "bar_type");

    const auto unbounded = scoof::redis::decode<Bar>(FieldList(with(parts, "high", "66000.0")), type);
    ASSERT_FALSE(unbounded);
    EXPECT_EQ(unbounded.error().errc, ParseErrc::invalid_field);
}

TEST(RedisCodecTest, FundingRoundTripsWithAndWithoutAMarkPrice) {
    const auto marked = encoded(funding(Price<>(670012, 1)));
    EXPECT_EQ(value_of(marked, "rate"), "-0.000125");
    const auto decoded = scoof::redis::decode<FundingRate>(FieldList(marked));
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->rate(), Rate<>(-125, 6));
    EXPECT_EQ(decoded->funding_time(), 1'700'006'400'000ms);
    EXPECT_EQ(decoded->mark_price(), Price<>(670012, 1));

    const auto unmarked = encoded(funding(std::nullopt));
    EXPECT_FALSE(value_of(unmarked, "mark_price"));
    const auto without = scoof::redis::decode<FundingRate>(FieldList(unmarked));
    ASSERT_TRUE(without);
    EXPECT_FALSE(without->mark_price());

    const auto malformed = scoof::redis::decode<FundingRate>(FieldList(with(marked, "mark_price", "abc")));
    ASSERT_FALSE(malformed);
    EXPECT_EQ(malformed.error().field, "mark_price");
}

TEST(RedisCodecTest, BookRoundTripsEveryAction) {
    const auto parts = encoded(book());
    EXPECT_EQ(value_of(parts, "deltas"), "clear;add,bid,67000.0,1.200;update,ask,67001.0,0.000;delete,ask,67002.0");
    EXPECT_EQ(value_of(parts, "snapshot"), "1");

    const auto decoded = scoof::redis::decode<OrderBookDeltas>(FieldList(parts));
    ASSERT_TRUE(decoded) << to_string(decoded.error().errc) << " " << decoded.error().field;
    const auto original = book();
    EXPECT_EQ(decoded->instrument_id(), BTC);
    EXPECT_TRUE(decoded->is_snapshot());
    EXPECT_EQ(decoded->sequence(), 42u);
    EXPECT_EQ(decoded->price_precision(), 1);
    EXPECT_EQ(decoded->size_precision(), 3);
    ASSERT_EQ(decoded->deltas().size(), original.deltas().size());
    for (std::size_t i = 0; i < original.deltas().size(); ++i) {
        EXPECT_EQ(decoded->deltas()[i], original.deltas()[i]) << "delta " << i;
    }
}

TEST(RedisCodecTest, BookOfNoLevelsKeepsItsPrecisions) {
    const auto empty = *OrderBookDeltas::from(BTC, 1, 3, {}, true, 0, 1ms, 2ms);
    const auto parts = encoded(empty);
    EXPECT_EQ(value_of(parts, "deltas"), "");

    const auto decoded = scoof::redis::decode<OrderBookDeltas>(FieldList(parts));
    ASSERT_TRUE(decoded);
    EXPECT_TRUE(decoded->deltas().empty());
    EXPECT_EQ(decoded->price_precision(), 1);
    EXPECT_EQ(decoded->size_precision(), 3);
}

TEST(RedisCodecTest, BookOfMalformedOrMisplacedDeltasIsInvalid) {
    const auto parts = encoded(book());
    for (const std::string_view deltas: {"add,bid,67000.0", "delete,ask,67002.0,1.000", "clear,bid", "add,top,67000.0,1.000", "move,bid,67000.0,1.000", "add,bid,67000.0,1.000;", "add,bid,67000.00,1.000"}) {
        const auto decoded = scoof::redis::decode<OrderBookDeltas>(FieldList(with(parts, "deltas", deltas)));
        ASSERT_FALSE(decoded) << deltas;
        EXPECT_EQ(decoded.error().errc, ParseErrc::invalid_field) << deltas;
        EXPECT_EQ(decoded.error().field, "deltas") << deltas;
    }
}

TEST(RedisCodecTest, AMissingFieldIsNamed) {
    const auto decoded = scoof::redis::decode<TradeTick>(FieldList(with(encoded(trade()), "ts_local", std::nullopt)));
    ASSERT_FALSE(decoded);
    EXPECT_EQ(decoded.error().errc, ParseErrc::missing_field);
    EXPECT_EQ(decoded.error().field, "ts_local");
}

TEST(RedisCodecTest, TheFirstErrorIsTheOneReported) {
    auto parts = with(encoded(trade()), "price", "x");
    parts = with(std::move(parts), "size", "-1");
    const auto decoded = scoof::redis::decode<TradeTick>(FieldList(parts));
    ASSERT_FALSE(decoded);
    EXPECT_EQ(decoded.error().field, "price");
}

TEST(RedisCodecTest, ASizeBelowZeroIsInvalid) {
    const auto decoded = scoof::redis::decode<TradeTick>(FieldList(with(encoded(trade()), "size", "-1.200")));
    ASSERT_FALSE(decoded);
    EXPECT_EQ(decoded.error().field, "size");
}

TEST(RedisCodecTest, UnknownFieldsArePassedOverAndTheFirstOfANameCounts) {
    auto parts = encoded(trade());
    parts.insert(parts.begin(), {"venue_seq", "991"});
    parts.insert(parts.end(), {"price", "1.00"}); // a second price, after the first
    const auto decoded = scoof::redis::decode<TradeTick>(FieldList(parts));
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->price(), Price<>(6700050, 2));
}

TEST(RedisCodecTest, EncodeAppendsToWhatIsThere) {
    std::vector<std::string> command{"md:trades:BTCUSDT-LINEAR.BYBIT", "*"};
    scoof::redis::encode(trade(), command);
    ASSERT_GT(command.size(), 2u);
    EXPECT_EQ(command[0], "md:trades:BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(command[1], "*");
    EXPECT_EQ(command[2], "instrument");
}

TEST(RedisCodecTest, AFillIsWrittenWhole) {
    const auto usdt = *scoof::Currency::from(8, "USDT");
    const scoof::OrderFilled fill{.client_order_id = *scoof::ClientOrderId::from("o-1"),
                                  .venue_order_id = *scoof::VenueOrderId::from("v-1"),
                                  .instrument_id = BTC,
                                  .trade_id = *scoof::TradeId::from("t-1"),
                                  .side = scoof::OrderSide::Sell,
                                  .last_quantity = Quantity<>(1200, 3),
                                  .last_price = Price<>(670005, 1),
                                  .liquidity_side = scoof::LiquiditySide::Maker,
                                  .commission = Money<>(-25, 8),
                                  .commission_currency = usdt,
                                  .ts_venue = 7ms,
                                  .ts_local = 8ms};
    const auto parts = encoded(fill);
    EXPECT_EQ(value_of(parts, "client_order_id"), "o-1");
    EXPECT_EQ(value_of(parts, "venue_order_id"), "v-1");
    EXPECT_EQ(value_of(parts, "trade_id"), "t-1");
    EXPECT_EQ(value_of(parts, "side"), "sell");
    EXPECT_EQ(value_of(parts, "quantity"), "1.200");
    EXPECT_EQ(value_of(parts, "price"), "67000.5");
    EXPECT_EQ(value_of(parts, "liquidity"), "maker");
    EXPECT_EQ(value_of(parts, "commission"), "-0.00000025"); // a rebate
    EXPECT_EQ(value_of(parts, "commission_currency"), "USDT");
    EXPECT_EQ(value_of(parts, "ts_local"), "8");
}

TEST(RedisCodecTest, APositionHasEveryFieldEmptyOnesToo) {
    const scoof::Position flat(BTC, 1, 3);
    const auto all = encoded_position(flat, std::nullopt);
    for (const std::string_view name: {"instrument", "side", "quantity", "average_price", "mark", "realized_pnl", "unrealized_pnl", "funding", "commissions", "fills", "ts_opened", "ts_last_venue", "ts_last_local"}) {
        EXPECT_TRUE(value_of(all, name)) << name;
    }
    EXPECT_EQ(FieldList(all).size(), 13u);
    EXPECT_EQ(value_of(all, "side"), "flat");
    EXPECT_EQ(value_of(all, "average_price"), "");
    EXPECT_EQ(value_of(all, "mark"), "");
    EXPECT_EQ(value_of(all, "unrealized_pnl"), "");
    EXPECT_EQ(value_of(all, "commissions"), "");
    EXPECT_EQ(value_of(all, "fills"), "0");

    // A mark at another precision than the instrument's values nothing, so is no mark.
    const auto mismatched = encoded_position(flat, Price<>(67000, 0));
    EXPECT_EQ(value_of(mismatched, "mark"), "");
}

TEST(RedisCodecTest, AnOptionalFieldWithoutAValueIsLeftOutOrEmptyAsAsked) {
    const auto omitted = encoded(funding(std::nullopt));
    EXPECT_FALSE(value_of(omitted, "mark_price"));

    std::vector<std::string> emptied;
    scoof::redis::encode(funding(std::nullopt), emptied, scoof::redis::Absent::empty);
    EXPECT_EQ(value_of(emptied, "mark_price"), "");

    // Either reads back as no value.
    for (const auto& parts: {omitted, emptied}) {
        const auto decoded = scoof::redis::decode<FundingRate>(FieldList(parts));
        ASSERT_TRUE(decoded) << decoded.error().field;
        EXPECT_FALSE(decoded->mark_price());
    }
}

TEST(RedisCodecTest, APositionLeavesOutWhatItHasNotWhenAsked) {
    const scoof::Position flat(BTC, 1, 3);
    std::vector<std::string> parts;
    scoof::redis::encode(scoof::MarkedPosition(flat, std::nullopt), parts);
    EXPECT_FALSE(value_of(parts, "average_price"));
    EXPECT_FALSE(value_of(parts, "mark"));
    EXPECT_FALSE(value_of(parts, "ts_opened")); // no fill has opened it
    EXPECT_FALSE(value_of(parts, "ts_last_venue")); // nor moved it
    EXPECT_FALSE(value_of(parts, "ts_last_local"));
    EXPECT_EQ(value_of(parts, "commissions"), ""); // a list, empty, is still written
    EXPECT_EQ(FieldList(parts).size(), 7u);
}

TEST(RedisCodecTest, ABookOfAPrecisionThatIsNoneIsInvalid) {
    // 255 marks a precision known at run time, and no precision a book can have.
    const auto decoded = scoof::redis::decode<OrderBookDeltas>(FieldList(with(encoded(book()), "price_precision", "255")));
    ASSERT_FALSE(decoded);
    EXPECT_EQ(decoded.error().errc, ParseErrc::invalid_field);
    EXPECT_EQ(decoded.error().field, "price_precision");
}

TEST(RedisCodecTest, ABarOfAnotherTypeIsInvalidBeforeAnythingElse) {
    // Its make() checks the type first: an entry of another stream is refused as such.
    const auto type = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    const auto bar = *Bar::from(type, Price<>(670000, 1), Price<>(670500, 1), Price<>(669800, 1), Price<>(670100, 1), Quantity<>(12345, 3), 1ms, 2ms);
    const auto other = *BarType::from("ETHUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    const auto decoded = scoof::redis::decode<Bar>(FieldList(with(encoded(bar), "high", "67050.00")), other);
    ASSERT_FALSE(decoded);
    EXPECT_EQ(decoded.error().field, "bar_type");
}

TEST(RedisCodecTest, NumbersAndVariantsAreWrittenAsTheirValues) {
    EXPECT_EQ(scoof::redis::field_text(1.75), "1.75");
    EXPECT_EQ(scoof::redis::field_text(0.1), "0.1"); // the shortest that reads back the same
    EXPECT_EQ(scoof::redis::field_text(true), "1");
    EXPECT_EQ(scoof::redis::field_text(std::int64_t{-3}), "-3");
    using Value = std::variant<bool, std::int64_t, double, std::string_view>;
    EXPECT_EQ(scoof::redis::field_text(Value(2.5)), "2.5");
    EXPECT_EQ(scoof::redis::field_text(Value(false)), "0");
    EXPECT_EQ(scoof::redis::field_text(Value(std::string_view("waiting"))), "waiting");
    EXPECT_EQ(scoof::redis::details::value_of<double>("1.75"), 1.75);
    EXPECT_FALSE(scoof::redis::details::value_of<double>("1.75x"));
}
