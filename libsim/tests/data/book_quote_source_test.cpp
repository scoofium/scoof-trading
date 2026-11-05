// Tests for BookQuoteSource: that recorded order book updates come with the quotes they make,
// one each time the top of the book changes.

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/data/BookQuoteSource.h"
#include "sim/data/BookQuoteStats.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::BookSide;
    using scoof::OrderBookDelta;
    using scoof::OrderBookDeltas;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::sim::test::btc;
    using namespace std::chrono_literals;

    // Gives the updates it was made with, in order.
    class Updates final {
    public:
        explicit Updates(std::vector<OrderBookDeltas> updates):
            _updates(std::move(updates)) {}

        [[nodiscard]]
        std::optional<OrderBookDeltas> next() {
            if (_next == _updates.size()) {
                return std::nullopt;
            }
            return _updates[_next++];
        }

    private:
        std::vector<OrderBookDeltas> _updates;
        std::size_t _next = 0;
    };

    using Source = scoof::sim::BookQuoteSource<Updates, QuoteTick, TradeTick, OrderBookDeltas>;

    // A level of the BTC perpetual: `price` tenths, `size` thousandths.
    OrderBookDelta level(const BookSide side, const std::int64_t price, const std::uint64_t size) {
        return OrderBookDelta::update(side, Price<>(price, 1), Quantity<>(size, 3));
    }

    OrderBookDeltas update(const std::uint64_t sequence, const std::chrono::milliseconds at, std::vector<OrderBookDelta> deltas, const bool snapshot = false) {
        return *OrderBookDeltas::from(btc(), 1, 3, std::move(deltas), snapshot, sequence, at, at + 5ms);
    }

    // What `source` gives, to its end: "book <sequence>" or "quote <bid>/<ask>".
    std::vector<std::string> read(Source& source) {
        std::vector<std::string> out;
        while (const auto item = source.next()) {
            if (const auto* quote = std::get_if<QuoteTick>(&*item)) {
                out.push_back(std::format("quote {}/{} at {}", quote->bid().raw(), quote->ask().raw(), quote->ts_venue().since_epoch().count()));
            } else {
                out.push_back(std::format("book {}", std::get<OrderBookDeltas>(*item).sequence()));
            }
        }
        return out;
    }
}

TEST(BookQuoteSourceTest, AQuoteFollowsEachUpdateThatChangesTheTop) {
    Source source(Updates({
        update(1, 1s, {level(BookSide::Bid, 650000, 1000), level(BookSide::Bid, 649990, 5000), level(BookSide::Ask, 650005, 2000)}, true),
        update(2, 2s, {level(BookSide::Bid, 649990, 7000)}),   // below the top: no quote
        update(3, 3s, {level(BookSide::Ask, 650005, 500)}),    // the best ask resized
        update(4, 4s, {level(BookSide::Bid, 650000, 0)}),      // the best bid goes
    }));
    EXPECT_EQ(read(source), (std::vector<std::string>{"book 1", "quote 650000/650005 at 1000", "book 2", "book 3", "quote 650000/650005 at 3000", "book 4",
                                                      "quote 649990/650005 at 4000"}));
    EXPECT_EQ(source.stats().updates, 4u);
    EXPECT_EQ(source.stats().quotes, 3u);
    EXPECT_EQ(source.stats().refused, 0u);

    // The book it kept is as the updates left it.
    ASSERT_NE(source.book(btc()), nullptr);
    EXPECT_EQ(source.book(btc())->best_bid()->price, Price<>(649990, 1));
    EXPECT_EQ(source.book(btc())->best_bid()->size, Quantity<>(7000, 3));
    EXPECT_EQ(source.book(*scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT")), nullptr);
}

TEST(BookQuoteSourceTest, TheQuoteIsTimedAsItsUpdate) {
    Source source(Updates({update(1, 1s, {level(BookSide::Bid, 650000, 1000), level(BookSide::Ask, 650005, 2000)}, true)}));
    ASSERT_TRUE(source.next());
    const auto item = source.next();
    ASSERT_TRUE(item);
    const QuoteTick& quote = std::get<QuoteTick>(*item);
    EXPECT_EQ(quote.instrument_id(), btc());
    EXPECT_EQ(quote.ts_venue(), 1s);
    EXPECT_EQ(quote.ts_local(), 1s + 5ms);
    EXPECT_EQ(quote.bid_size(), Quantity<>(1000, 3));
    EXPECT_EQ(quote.ask_size(), Quantity<>(2000, 3));
    EXPECT_FALSE(source.next());
}

TEST(BookQuoteSourceTest, ABookWithNoTopOrCrossedMakesNoQuote) {
    Source source(Updates({
        update(1, 1s, {level(BookSide::Bid, 650000, 1000)}, true),  // one side only
        update(2, 2s, {level(BookSide::Ask, 649995, 1000)}),        // crossed: the ask below the bid
        update(3, 3s, {level(BookSide::Ask, 649995, 0), level(BookSide::Ask, 650005, 1000)}),
    }));
    EXPECT_EQ(read(source), (std::vector<std::string>{"book 1", "book 2", "book 3", "quote 650000/650005 at 3000"}));
    EXPECT_EQ(source.stats().crossed, 1u);
    EXPECT_EQ(source.stats().quotes, 1u);
}

TEST(BookQuoteSourceTest, AnUpdateOutOfTurnIsGivenOnButLeavesTheBook) {
    scoof::sim::BookQuoteStats stats;
    Source source(Updates({
                      update(5, 1s, {level(BookSide::Bid, 650000, 1000), level(BookSide::Ask, 650005, 1000)}, true),
                      update(4, 2s, {level(BookSide::Bid, 650002, 1000)}), // older than the snapshot
                      update(6, 3s, {level(BookSide::Bid, 650001, 1000)}),
                  }),
                  stats);
    EXPECT_EQ(read(source), (std::vector<std::string>{"book 5", "quote 650000/650005 at 1000", "book 4", "book 6", "quote 650001/650005 at 3000"}));
    // Counted where the caller asked, for when the source is gone.
    EXPECT_EQ(stats.updates, 3u);
    EXPECT_EQ(stats.refused, 1u);
    EXPECT_EQ(stats.quotes, 2u);
}
