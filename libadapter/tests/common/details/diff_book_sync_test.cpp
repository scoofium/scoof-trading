#include <gtest/gtest.h>

#include <optional>
#include <vector>

#include "adapter/common/details/DiffBookSync.h"

namespace {
    using scoof::adapter::details::DiffIds;
    using Sync = scoof::adapter::details::DiffBookSync<int>;
    using Step = Sync::Step;

    // A change of Binance's futures: its ids, and the last of the one before.
    DiffIds futures(const std::uint64_t first, const std::uint64_t last, const std::uint64_t previous) {
        return {.first = first, .last = last, .previous = previous};
    }

    // A change of Binance's spot, which follows the one before without a gap.
    DiffIds spot(const std::uint64_t first, const std::uint64_t last) {
        return {.first = first, .last = last};
    }
}

TEST(DiffBookSyncTest, KeepsChangesUntilTheSnapshotThenAppliesThoseAfterIt) {
    Sync sync;
    EXPECT_FALSE(sync.needs_snapshot()); // not before a change has come
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    EXPECT_TRUE(sync.needs_snapshot());
    sync.fetching();
    EXPECT_FALSE(sync.needs_snapshot());
    EXPECT_EQ(sync.change(2, futures(111, 120, 110)), Step::kept);
    EXPECT_EQ(sync.change(3, futures(121, 130, 120)), Step::kept);

    // The first change after it holds the snapshot's id: 115 is within 111-120.
    const auto after = sync.snapshot(115);
    ASSERT_TRUE(after);
    EXPECT_EQ(*after, (std::vector{2, 3}));
    EXPECT_TRUE(sync.synced());
    EXPECT_EQ(sync.last_id(), 130u);

    EXPECT_EQ(sync.change(4, futures(131, 140, 130)), Step::apply);
    EXPECT_EQ(sync.last_id(), 140u);
}

TEST(DiffBookSyncTest, AChangeEndingAtTheSnapshotIsInItAlready) {
    Sync sync;
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    const auto after = sync.snapshot(110);
    ASSERT_TRUE(after);
    EXPECT_TRUE(after->empty());

    // None kept after it: the next live change is the first.
    EXPECT_EQ(sync.change(2, futures(105, 110, 99)), Step::stale);
    EXPECT_EQ(sync.change(3, futures(111, 118, 110)), Step::apply);
}

TEST(DiffBookSyncTest, ASnapshotBetweenTwoChangesIsFollowedByTheSecond) {
    // Binance's futures testnet numbers a book's updates with gaps: the snapshot's id is of
    // neither change, and the one after it does not hold the id after it.
    Sync sync;
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    EXPECT_EQ(sync.change(2, futures(140, 150, 110)), Step::kept);
    const auto after = sync.snapshot(120);
    ASSERT_TRUE(after);
    EXPECT_EQ(*after, (std::vector{2}));
    EXPECT_TRUE(sync.synced());

    // Likewise a live change, when none kept is past the snapshot.
    Sync live;
    EXPECT_EQ(live.change(1, futures(100, 110, 99)), Step::kept);
    ASSERT_TRUE(live.snapshot(120));
    EXPECT_EQ(live.change(2, futures(140, 150, 110)), Step::apply);
    EXPECT_EQ(live.change(3, futures(160, 170, 155)), Step::lost); // one between went missing
}

TEST(DiffBookSyncTest, ASnapshotOlderThanTheChangesKeptIsRefused) {
    Sync sync;
    EXPECT_EQ(sync.change(1, futures(200, 210, 199)), Step::kept);
    sync.fetching();
    EXPECT_FALSE(sync.snapshot(150)); // 151 to 199 are in neither
    EXPECT_FALSE(sync.synced());
    EXPECT_FALSE(sync.needs_snapshot()); // the changes kept went with it, until the next
    EXPECT_EQ(sync.change(2, futures(211, 220, 210)), Step::kept);
    EXPECT_TRUE(sync.needs_snapshot());
}

TEST(DiffBookSyncTest, AGapAmongTheChangesKeptIsRefused) {
    Sync sync;
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    EXPECT_EQ(sync.change(2, futures(121, 130, 120)), Step::kept); // 111 to 120 went missing
    EXPECT_FALSE(sync.snapshot(105));
}

TEST(DiffBookSyncTest, AGapOnceInSyncLosesItAndKeepsTheChange) {
    Sync sync;
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    ASSERT_TRUE(sync.snapshot(105));
    EXPECT_EQ(sync.change(2, futures(121, 130, 120)), Step::lost);
    EXPECT_FALSE(sync.synced());
    EXPECT_TRUE(sync.needs_snapshot());

    // The change that found the gap is applied after the next snapshot.
    const auto after = sync.snapshot(125);
    ASSERT_TRUE(after);
    EXPECT_EQ(*after, (std::vector{2}));
}

TEST(DiffBookSyncTest, SpotChangesFollowWithoutAGap) {
    Sync sync;
    EXPECT_EQ(sync.change(1, spot(100, 110)), Step::kept);
    const auto after = sync.snapshot(99); // the first holds 100, the id after it
    ASSERT_TRUE(after);
    EXPECT_EQ(*after, (std::vector{1}));
    EXPECT_EQ(sync.change(2, spot(111, 115)), Step::apply);
    EXPECT_EQ(sync.change(3, spot(117, 120)), Step::lost);
}

TEST(DiffBookSyncTest, AFailedFetchIsAskedForAgain) {
    Sync sync;
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    sync.fetching();
    sync.fetch_failed();
    EXPECT_TRUE(sync.needs_snapshot());
}

TEST(DiffBookSyncTest, KeepsAtMostSoManyChanges) {
    Sync sync(2);
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    EXPECT_EQ(sync.change(2, futures(111, 120, 110)), Step::kept);
    EXPECT_EQ(sync.change(3, futures(121, 130, 120)), Step::kept); // the first goes
    EXPECT_FALSE(sync.snapshot(105));                              // which 105 needed
}

TEST(DiffBookSyncTest, LoseForgetsWhatWasKept) {
    Sync sync;
    EXPECT_EQ(sync.change(1, futures(100, 110, 99)), Step::kept);
    ASSERT_TRUE(sync.snapshot(105));
    sync.lose();
    EXPECT_FALSE(sync.synced());
    EXPECT_FALSE(sync.needs_snapshot());
}
