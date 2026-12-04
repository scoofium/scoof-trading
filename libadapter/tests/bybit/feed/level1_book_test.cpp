#include <gtest/gtest.h>

#include "adapter/bybit/details/Level1Book.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::adapter::bybit::details::Level1Book;
    using scoof::protocol::Decimal;

    api::OrderBookLevel level(const std::int64_t price, const std::int64_t size) {
        return {Decimal(price, 1), Decimal(size, 3)};
    }

    api::OrderBookUpdate update(const api::UpdateType type, std::vector<api::OrderBookLevel> bids, std::vector<api::OrderBookLevel> asks) {
        api::OrderBookUpdate out;
        out.type = type;
        out.bids = std::move(bids);
        out.asks = std::move(asks);
        return out;
    }
}

TEST(Level1BookTest, SnapshotSetsBothSides) {
    Level1Book book;
    EXPECT_TRUE(book.apply(update(api::UpdateType::Snapshot, {level(1000, 5)}, {level(1001, 7)})));
    ASSERT_TRUE(book.bid() && book.ask());
    EXPECT_EQ(book.bid()->price, Decimal(1000, 1));
    EXPECT_EQ(book.ask()->size, Decimal(7, 3));

    // The same again is no change; another size is.
    EXPECT_FALSE(book.apply(update(api::UpdateType::Snapshot, {level(1000, 5)}, {level(1001, 7)})));
    EXPECT_TRUE(book.apply(update(api::UpdateType::Snapshot, {level(1000, 6)}, {level(1001, 7)})));
}

TEST(Level1BookTest, SnapshotWithAnEmptySideClearsIt) {
    Level1Book book;
    ASSERT_TRUE(book.apply(update(api::UpdateType::Snapshot, {level(1000, 5)}, {level(1001, 7)})));
    EXPECT_TRUE(book.apply(update(api::UpdateType::Snapshot, {level(1000, 5)}, {})));
    EXPECT_FALSE(book.ask());
}

TEST(Level1BookTest, DeltaReplacesOrRemovesTheBest) {
    Level1Book book;
    ASSERT_TRUE(book.apply(update(api::UpdateType::Snapshot, {level(1000, 5)}, {level(1001, 7)})));
    EXPECT_TRUE(book.apply(update(api::UpdateType::Delta, {level(1000, 9)}, {})));
    EXPECT_EQ(book.bid()->size, Decimal(9, 3));

    // A size of 0 at another price than the best is no change.
    EXPECT_FALSE(book.apply(update(api::UpdateType::Delta, {}, {level(1005, 0)})));
    EXPECT_TRUE(book.apply(update(api::UpdateType::Delta, {}, {level(1001, 0)})));
    EXPECT_FALSE(book.ask());
}

TEST(Level1BookTest, ClearForgetsTheBook) {
    Level1Book book;
    ASSERT_TRUE(book.apply(update(api::UpdateType::Snapshot, {level(1000, 5)}, {level(1001, 7)})));
    book.clear();
    EXPECT_FALSE(book.bid());
    EXPECT_FALSE(book.ask());
}
