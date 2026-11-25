// Tests for order book deltas and the OrderBook they keep up to date.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <string_view>
#include <vector>

#include "model/book/BookAction.h"
#include "model/book/BookError.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBook.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/tick/AggressorSide.h"

namespace {
    using scoof::BookAction;
    using scoof::BookError;
    using scoof::BookLevel;
    using scoof::BookSide;
    using scoof::OrderBook;
    using scoof::OrderBookDelta;
    using scoof::OrderBookDeltas;
    using scoof::Price;
    using scoof::Quantity;
    using namespace std::chrono_literals;

    constexpr auto BTCUSDT = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    constexpr auto ETHUSDT = *scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT");

    // Prices at 0.1, sizes at 0.001.
    constexpr Price px(const std::int64_t raw) {
        return Price(raw, 1);
    }

    constexpr Quantity qty(const std::uint64_t raw) {
        return Quantity(raw, 3);
    }

    constexpr OrderBookDelta bid(const std::int64_t price, const std::uint64_t size) {
        return OrderBookDelta::add(BookSide::Bid, px(price), qty(size));
    }

    constexpr OrderBookDelta ask(const std::int64_t price, const std::uint64_t size) {
        return OrderBookDelta::add(BookSide::Ask, px(price), qty(size));
    }

    OrderBookDeltas deltas(std::vector<OrderBookDelta> changes, const bool snapshot = false, const std::uint64_t sequence = 0,
                           const std::chrono::milliseconds ts_venue = 1000ms) {
        return *OrderBookDeltas::from(BTCUSDT, 1, 3, std::move(changes), snapshot, sequence, ts_venue, ts_venue + 5ms);
    }

    OrderBookDeltas snapshot(std::vector<OrderBookDelta> changes, const std::uint64_t sequence = 0) {
        return deltas(std::move(changes), true, sequence);
    }

    // A book with bids at 100.0, 99.9, 99.5 and asks at 100.1, 100.4, as a snapshot made it.
    OrderBook book() {
        OrderBook out(BTCUSDT, 1, 3);
        EXPECT_TRUE(out.apply(snapshot({bid(1000, 1500), bid(995, 3000), bid(999, 2000), ask(1004, 4000), ask(1001, 500)}, 10)));
        return out;
    }
}

static_assert(scoof::MarketData<OrderBookDeltas>);
static_assert(scoof::DataTraits<OrderBookDeltas>::name == "book_deltas");

TEST(OrderBookDeltas, KeepWhatTheyAreMadeOf) {
    const auto made = OrderBookDeltas::from(BTCUSDT, 1, 3, {bid(1000, 1500), OrderBookDelta::remove(BookSide::Ask, px(1001))}, true, 42, 1000ms, 1005ms);
    ASSERT_TRUE(made);
    EXPECT_EQ(made->instrument_id(), BTCUSDT);
    EXPECT_EQ(scoof::DataTraits<OrderBookDeltas>::key(*made), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_TRUE(made->is_snapshot());
    EXPECT_EQ(made->sequence(), 42u);
    EXPECT_EQ(made->ts_venue(), 1000ms);
    EXPECT_EQ(made->ts_local(), 1005ms);
    ASSERT_EQ(made->deltas().size(), 2u);
    EXPECT_EQ(made->deltas()[0], bid(1000, 1500));
    EXPECT_EQ(made->deltas()[1].action(), BookAction::Delete);
    EXPECT_EQ(made->deltas()[1].side(), BookSide::Ask);
}

TEST(OrderBookDeltas, PrecisionsMustBeTheBooks) {
    const auto make = [](const OrderBookDelta delta) { return OrderBookDeltas::from(BTCUSDT, 1, 3, {delta}, false, 0, 0ms, 0ms); };
    EXPECT_FALSE(make(OrderBookDelta::add(BookSide::Bid, Price(10000, 2), qty(1))));                // price
    EXPECT_FALSE(make(OrderBookDelta::update(BookSide::Ask, px(1000), Quantity(1, 4))));            // size
    EXPECT_FALSE(make(OrderBookDelta::remove(BookSide::Bid, Price(10000, 2))));                     // a delete's price
    EXPECT_TRUE(make(OrderBookDelta::remove(BookSide::Bid, px(1000))));                               // a delete's size is not looked at
    EXPECT_TRUE(make(OrderBookDelta::clear()));                                                       // nor anything of a clear
    EXPECT_TRUE(OrderBookDeltas::from(BTCUSDT, 1, 3, {}, false, 0, 0ms, 0ms));                        // nothing at all
}

TEST(OrderBook, ASnapshotSortsEachSideBestFirst) {
    const auto made = book();
    EXPECT_EQ(made.levels(BookSide::Bid), 3u);
    EXPECT_EQ(made.levels(BookSide::Ask), 2u);
    EXPECT_EQ(made.best_bid(), (BookLevel{px(1000), qty(1500)}));
    EXPECT_EQ(made.best_ask(), (BookLevel{px(1001), qty(500)}));
    EXPECT_EQ(made.depth(BookSide::Bid, 10), (std::vector<BookLevel>{{px(1000), qty(1500)}, {px(999), qty(2000)}, {px(995), qty(3000)}}));
    EXPECT_EQ(made.depth(BookSide::Ask, 1), (std::vector<BookLevel>{{px(1001), qty(500)}}));
    EXPECT_EQ(made.level(BookSide::Bid, 2), (BookLevel{px(995), qty(3000)}));
    EXPECT_FALSE(made.level(BookSide::Bid, 3));
    EXPECT_EQ(made.size_at(BookSide::Ask, px(1004)), qty(4000));
    EXPECT_EQ(made.size_at(BookSide::Ask, px(1002)), qty(0));
    EXPECT_EQ(made.size_at(BookSide::Ask, Price(10040, 2)), qty(0)); // another precision: not there
    EXPECT_EQ(made.sequence(), 10u);
    EXPECT_EQ(made.ts_venue(), 1000ms);
    EXPECT_EQ(made.update_count(), 1u);
}

TEST(OrderBook, UpdatesAddResizeAndDeleteLevels) {
    auto made = book();
    ASSERT_TRUE(made.apply(deltas({
        bid(997, 700),                                              // between two levels
        OrderBookDelta::update(BookSide::Bid, px(1000), qty(100)), // resized
        OrderBookDelta::remove(BookSide::Ask, px(1001)),            // the best ask goes
        OrderBookDelta::update(BookSide::Ask, px(1004), qty(0)),    // zero deletes too, as venues send it
        OrderBookDelta::remove(BookSide::Bid, px(500)),             // not there: nothing happens
        ask(1010, 1),
    })));
    EXPECT_EQ(made.depth(BookSide::Bid, 10),
              (std::vector<BookLevel>{{px(1000), qty(100)}, {px(999), qty(2000)}, {px(997), qty(700)}, {px(995), qty(3000)}}));
    EXPECT_EQ(made.depth(BookSide::Ask, 10), (std::vector<BookLevel>{{px(1010), qty(1)}}));
    EXPECT_EQ(made.update_count(), 2u);
}

TEST(OrderBook, ASnapshotReplacesTheBook) {
    auto made = book();
    ASSERT_TRUE(made.apply(snapshot({bid(900, 1), ask(901, 2)})));
    EXPECT_EQ(made.depth(BookSide::Bid, 10), (std::vector<BookLevel>{{px(900), qty(1)}}));
    EXPECT_EQ(made.depth(BookSide::Ask, 10), (std::vector<BookLevel>{{px(901), qty(2)}}));
}

TEST(OrderBook, AClearEmptiesBothSidesWhereItComes) {
    auto made = book();
    ASSERT_TRUE(made.apply(deltas({OrderBookDelta::clear(), bid(800, 5)})));
    EXPECT_EQ(made.depth(BookSide::Bid, 10), (std::vector<BookLevel>{{px(800), qty(5)}}));
    EXPECT_EQ(made.levels(BookSide::Ask), 0u);
}

TEST(OrderBook, OldUpdatesAreRefused) {
    auto made = book(); // at sequence 10
    EXPECT_EQ(made.apply(deltas({bid(1, 1)}, false, 10)), std::unexpected(BookError::Stale));
    EXPECT_EQ(made.apply(deltas({bid(1, 1)}, false, 9)), std::unexpected(BookError::Stale));
    EXPECT_EQ(made.size_at(BookSide::Bid, px(1)), qty(0)); // left as it was
    EXPECT_TRUE(made.apply(deltas({bid(1, 1)}, false, 11)));
    EXPECT_TRUE(made.apply(deltas({bid(2, 1)}, false, 0))); // no sequence: always applies
    EXPECT_EQ(made.sequence(), 11u);
    EXPECT_TRUE(made.apply(snapshot({bid(3, 1)}, 1)));      // a snapshot starts the numbering over
    EXPECT_EQ(made.sequence(), 1u);
    EXPECT_TRUE(made.apply(deltas({bid(4, 1)}, false, 2)));
}

TEST(OrderBook, OtherInstrumentsAndPrecisionsAreRefused) {
    auto made = book();
    const auto other = *OrderBookDeltas::from(ETHUSDT, 1, 3, {bid(1, 1)}, false, 0, 0ms, 0ms);
    EXPECT_EQ(made.apply(other), std::unexpected(BookError::WrongInstrument));
    const auto finer = *OrderBookDeltas::from(BTCUSDT, 2, 3, {OrderBookDelta::add(BookSide::Bid, Price(1, 2), qty(1))}, false, 0, 0ms, 0ms);
    EXPECT_EQ(made.apply(finer), std::unexpected(BookError::WrongPrecision));
    EXPECT_EQ(made.update_count(), 1u);
    EXPECT_EQ(made.levels(BookSide::Bid), 3u);
}

TEST(OrderBook, TheTopOfTheBook) {
    auto made = book();
    EXPECT_EQ(made.spread(), px(1));
    EXPECT_EQ(made.midpoint(), Price(10005, 2)); // 100.05: one more digit, exactly
    EXPECT_FALSE(made.crossed());

    const auto quote = made.to_quote(2000ms);
    ASSERT_TRUE(quote);
    EXPECT_EQ(quote->instrument_id(), BTCUSDT);
    EXPECT_EQ(quote->bid(), px(1000));
    EXPECT_EQ(quote->ask(), px(1001));
    EXPECT_EQ(quote->bid_size(), qty(1500));
    EXPECT_EQ(quote->ask_size(), qty(500));
    EXPECT_EQ(quote->ts_venue(), 1000ms);
    EXPECT_EQ(quote->ts_local(), 2000ms);

    ASSERT_TRUE(made.apply(deltas({bid(1002, 1)})));
    EXPECT_TRUE(made.crossed());
    EXPECT_EQ(made.spread(), px(-1));
    EXPECT_FALSE(made.to_quote(3000ms)) << "no quote is crossed";
}

TEST(OrderBook, AnEmptySideHasNoTop) {
    OrderBook made(BTCUSDT, 1, 3);
    EXPECT_TRUE(made.empty());
    EXPECT_FALSE(made.best_bid());
    ASSERT_TRUE(made.apply(deltas({bid(1000, 1)})));
    EXPECT_FALSE(made.empty());
    EXPECT_FALSE(made.spread());
    EXPECT_FALSE(made.midpoint());
    EXPECT_FALSE(made.crossed());
    EXPECT_FALSE(made.to_quote(0ms));
}

TEST(OrderBook, LevelsAreVisitedBestFirstUntilTold) {
    const auto made = book();
    std::vector<std::int64_t> all;
    made.for_each_level(BookSide::Bid, [&](const BookLevel& level) { all.push_back(level.price.raw()); });
    EXPECT_EQ(all, (std::vector<std::int64_t>{1000, 999, 995}));
    std::vector<std::int64_t> two;
    made.for_each_level(BookSide::Bid, [&](const BookLevel& level) {
        two.push_back(level.price.raw());
        return two.size() < 2;
    });
    EXPECT_EQ(two, (std::vector<std::int64_t>{1000, 999}));
}

TEST(OrderBook, ClearingForgetsTheSequence) {
    auto made = book();
    made.clear();
    EXPECT_TRUE(made.empty());
    EXPECT_EQ(made.sequence(), 0u);
    EXPECT_TRUE(made.apply(deltas({bid(1, 1)}, false, 3))); // older than before, but the book starts over
}

TEST(OrderBook, MatchesASimpleBookOverManyRandomUpdates) {
    std::mt19937_64 random(7);
    OrderBook made(BTCUSDT, 1, 3);
    std::map<std::int64_t, std::uint64_t, std::greater<>> bids;
    std::map<std::int64_t, std::uint64_t> asks;
    for (int round = 0; round < 2000; ++round) {
        std::vector<OrderBookDelta> changes;
        const bool snap = round % 500 == 0;
        if (snap) {
            bids.clear();
            asks.clear();
        }
        const int count = static_cast<int>(random() % 8) + 1;
        for (int i = 0; i < count; ++i) {
            const auto side = random() % 2 == 0 ? BookSide::Bid : BookSide::Ask;
            // Bids below 1000 and asks above, mostly near the top, as on a venue.
            const auto offset = static_cast<std::int64_t>(random() % 3 == 0 ? random() % 200 : random() % 10);
            const auto price = side == BookSide::Bid ? 999 - offset : 1001 + offset;
            const auto size = random() % 4 == 0 ? 0 : random() % 10000 + 1;
            changes.push_back(random() % 5 == 0 ? OrderBookDelta::remove(side, px(price)) : OrderBookDelta::update(side, px(price), qty(size)));
            const auto applied = changes.back().action() == BookAction::Delete ? 0 : size;
            if (side == BookSide::Bid && applied == 0) {
                bids.erase(price);
            } else if (side == BookSide::Bid) {
                bids[price] = applied;
            } else if (applied == 0) {
                asks.erase(price);
            } else {
                asks[price] = applied;
            }
        }
        ASSERT_TRUE(made.apply(deltas(std::move(changes), snap, static_cast<std::uint64_t>(round + 1))));

        std::vector<BookLevel> expected_bids;
        for (const auto& [price, size]: bids) {
            expected_bids.push_back({px(price), qty(size)});
        }
        std::vector<BookLevel> expected_asks;
        for (const auto& [price, size]: asks) {
            expected_asks.push_back({px(price), qty(size)});
        }
        ASSERT_EQ(made.depth(BookSide::Bid, 1000), expected_bids) << "round " << round;
        ASSERT_EQ(made.depth(BookSide::Ask, 1000), expected_asks) << "round " << round;
    }
}

TEST(OrderBook, ExtremePricesHaveNoSpreadOrMidpoint) {
    // Prices this far apart are absurd, but their spread and midpoint must not wrap round.
    constexpr std::int64_t MAX = std::numeric_limits<std::int64_t>::max();
    OrderBook made(BTCUSDT, 1, 3);
    ASSERT_TRUE(made.apply(deltas({OrderBookDelta::add(BookSide::Bid, px(-MAX), qty(1)), OrderBookDelta::add(BookSide::Ask, px(MAX), qty(1))})));
    EXPECT_FALSE(made.spread());
    EXPECT_EQ(made.midpoint(), Price(0, 2)); // -MAX + MAX is 0
    ASSERT_TRUE(made.apply(deltas({OrderBookDelta::add(BookSide::Bid, px(MAX - 1), qty(1))})));
    EXPECT_FALSE(made.midpoint()); // the sum overflows
}

TEST(BookNames, NameEachValue) {
    EXPECT_EQ(to_string(scoof::BookSide::Bid), "bid");
    EXPECT_EQ(to_string(scoof::BookAction::Clear), "clear");
    EXPECT_EQ(to_string(scoof::BookError::Stale), "stale");
    EXPECT_EQ(to_string(scoof::AggressorSide::NoAggressor), "none");
    EXPECT_EQ(std::format("{} {} {}", scoof::BookSide::Ask, scoof::BookAction::Delete, scoof::AggressorSide::Seller), "ask delete seller");
}
