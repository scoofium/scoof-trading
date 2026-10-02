#include <gtest/gtest.h>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <memory_resource>
#include <numeric>
#include <random>
#include <ranges>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>
#include <version>

#ifdef __cpp_lib_hive
#include <hive>
#endif

#include "../lib/tools/Hive.h"
#include "../lib/tools/MultiHive.h"

using scoof::Hive;
using scoof::HiveLimits;

namespace {
    std::vector<int> iota(const int from, const int to) {
        std::vector<int> result(static_cast<std::size_t>(to - from));
        std::iota(result.begin(), result.end(), from);
        return result;
    }

    template<typename H>
    std::vector<typename H::value_type> sorted(const H& hive) {
        std::vector<typename H::value_type> result(hive.begin(), hive.end());
        std::ranges::sort(result);
        return result;
    }

    /// Iterates backwards and checks it visits exactly the forward sequence, reversed.
    template<typename H>
    void expect_consistent_iteration(const H& hive) {
        const std::vector<typename H::value_type> forward(hive.begin(), hive.end());
        std::vector<typename H::value_type> backward(hive.rbegin(), hive.rend());
        std::ranges::reverse(backward);
        EXPECT_EQ(forward.size(), hive.size());
        EXPECT_EQ(forward, backward);
    }

    /// Checks for_each, const and not, visits exactly what the iterators do, in the same order.
    template<typename T, typename A>
    void expect_for_each_matches_iteration(Hive<T, A>& hive) {
        const std::vector<T> iterated(hive.begin(), hive.end());
        std::vector<T> visited;
        hive.for_each([&](T& value) { visited.push_back(value); });
        EXPECT_EQ(visited, iterated);
        visited.clear();
        std::as_const(hive).for_each([&](const T& value) { visited.push_back(value); });
        EXPECT_EQ(visited, iterated);
    }
}

// ---- Standard interface ---------------------------------------------------------------------------
// Only behavior std::hive guarantees, so the suite also runs against it where the library has one.

template<typename H>
class HiveInterfaceTest: public ::testing::Test {};

using Hives = ::testing::Types<
    Hive<int>,
    scoof::pmr::Hive<int>
#ifdef __cpp_lib_hive
    , std::hive<int>
    , std::pmr::hive<int>
#endif
>;
TYPED_TEST_SUITE(HiveInterfaceTest, Hives);

TYPED_TEST(HiveInterfaceTest, ModelsTheStandardConcepts) {
    using H = TypeParam;
    static_assert(std::ranges::bidirectional_range<H>);
    static_assert(std::ranges::bidirectional_range<const H>);
    static_assert(std::ranges::sized_range<H>);
    static_assert(std::ranges::common_range<H>);
    static_assert(std::bidirectional_iterator<typename H::iterator>);
    static_assert(std::bidirectional_iterator<typename H::const_iterator>);
    static_assert(std::totally_ordered<typename H::iterator>);
    static_assert(std::convertible_to<typename H::iterator, typename H::const_iterator>);
    static_assert(!std::convertible_to<typename H::const_iterator, typename H::iterator>);
    static_assert(std::same_as<std::iter_reference_t<typename H::const_iterator>, const int&>);
    static_assert(std::same_as<typename H::value_type, int>);
    static_assert(std::is_nothrow_move_constructible_v<H>);
}

TYPED_TEST(HiveInterfaceTest, StartsEmpty) {
    const TypeParam hive;
    EXPECT_TRUE(hive.empty());
    EXPECT_EQ(hive.size(), 0u);
    EXPECT_EQ(hive.begin(), hive.end());
    EXPECT_EQ(hive.rbegin(), hive.rend());
    EXPECT_GE(hive.max_size(), 1u);
}

TYPED_TEST(HiveInterfaceTest, InsertReturnsTheNewElement) {
    TypeParam hive;
    for (int i = 0; i < 100; ++i) {
        const auto it = hive.insert(i);
        EXPECT_EQ(*it, i);
    }
    const int value = 7;
    EXPECT_EQ(*hive.insert(value), 7);
    EXPECT_EQ(*hive.emplace(8), 8);
    EXPECT_EQ(*hive.emplace_hint(hive.begin(), 9), 9);
    EXPECT_EQ(*hive.insert(hive.cend(), 10), 10);

    EXPECT_EQ(hive.size(), 104u);
    EXPECT_FALSE(hive.empty());
    auto expected = iota(0, 100);
    expected.insert(expected.end(), {7, 8, 9, 10});
    std::ranges::sort(expected);
    EXPECT_EQ(sorted(hive), expected);
}

TYPED_TEST(HiveInterfaceTest, ElementsNeverMove) {
    TypeParam hive;
    std::vector<int*> pointers;
    for (int i = 0; i < 1000; ++i) {
        pointers.push_back(std::addressof(*hive.insert(i)));
    }
    erase_if(hive, [](const int v) { return v % 2 != 0; });
    for (int i = 1000; i < 2000; ++i) {
        hive.insert(i);
    }

    for (int i = 0; i < 1000; i += 2) {
        EXPECT_EQ(*pointers[static_cast<std::size_t>(i)], i);
    }
    EXPECT_EQ(hive.size(), 1500u);
}

TYPED_TEST(HiveInterfaceTest, EraseReturnsTheFollowingElement) {
    TypeParam hive(std::from_range, iota(0, 300));
    std::size_t visited = 0;
    for (auto it = hive.begin(); it != hive.end();) {
        ++visited;
        it = *it % 3 == 0 ? hive.erase(it) : std::next(it);
    }

    EXPECT_EQ(visited, 300u); // every element was seen exactly once
    EXPECT_EQ(hive.size(), 200u);
    EXPECT_TRUE(std::ranges::none_of(hive, [](const int v) { return v % 3 == 0; }));
    expect_consistent_iteration(hive);
}

TYPED_TEST(HiveInterfaceTest, EraseRange) {
    TypeParam hive(std::from_range, iota(0, 100));
    const auto after = hive.erase(std::next(hive.cbegin(), 10), std::next(hive.cbegin(), 20));
    EXPECT_EQ(hive.size(), 90u);
    EXPECT_EQ(std::distance(hive.begin(), after), 10);

    const auto tail = hive.erase(std::next(hive.cbegin(), 50), hive.cend()); // end() may move: compare after
    EXPECT_EQ(tail, hive.end());
    EXPECT_EQ(hive.size(), 50u);
    expect_consistent_iteration(hive);

    const auto all = hive.erase(hive.cbegin(), hive.cend());
    EXPECT_EQ(all, hive.end());
    EXPECT_TRUE(hive.empty());
    EXPECT_EQ(hive.begin(), hive.end());
}

TYPED_TEST(HiveInterfaceTest, ErasedSlotsAreReused) {
    TypeParam hive(std::from_range, iota(0, 1000));
    const auto capacity = hive.capacity();
    erase_if(hive, [](const int v) { return v % 2 == 0; });
    for (int i = 0; i < 500; ++i) {
        hive.insert(-i);
    }
    EXPECT_EQ(hive.size(), 1000u);
    EXPECT_EQ(hive.capacity(), capacity);
}

TYPED_TEST(HiveInterfaceTest, IteratorsAreOrderedLikeIteration) {
    TypeParam hive(std::from_range, iota(0, 200));
    erase_if(hive, [](const int v) { return v % 7 == 0; });

    for (auto it = hive.begin(), next = std::next(it); next != hive.end(); ++it, ++next) {
        EXPECT_LT(it, next);
        EXPECT_EQ(it <=> next, std::strong_ordering::less);
    }
    EXPECT_LT(hive.begin(), hive.end());
    const typename TypeParam::const_iterator first = hive.begin();
    EXPECT_EQ(first, hive.begin()); // const and mutable iterators compare
}

TYPED_TEST(HiveInterfaceTest, BlockLimitsBoundBlockCapacity) {
    using Limits = decltype(TypeParam::block_capacity_default_limits());
    const auto hard = TypeParam::block_capacity_hard_limits();
    const auto defaults = TypeParam::block_capacity_default_limits();
    EXPECT_LE(hard.min, defaults.min);
    EXPECT_LE(defaults.min, defaults.max);
    EXPECT_LE(defaults.max, hard.max);

    TypeParam hive(Limits(4, 4));
    EXPECT_EQ(hive.block_capacity_limits().min, 4u);
    EXPECT_EQ(hive.block_capacity_limits().max, 4u);
    hive.insert_range(iota(0, 10));
    EXPECT_EQ(hive.capacity(), 12u); // three blocks of four

    hive.reshape(Limits(16, 32));
    EXPECT_EQ(hive.block_capacity_limits().min, 16u);
    EXPECT_EQ(sorted(hive), iota(0, 10));
    EXPECT_GE(hive.capacity(), 16u);
    expect_consistent_iteration(hive);
}

TYPED_TEST(HiveInterfaceTest, ReserveAndTrimCapacity) {
    TypeParam hive;
    hive.reserve(100);
    EXPECT_GE(hive.capacity(), 100u);
    EXPECT_TRUE(hive.empty());

    hive.trim_capacity();
    EXPECT_EQ(hive.capacity(), 0u);

    hive.insert_range(iota(0, 100));
    hive.clear();
    hive.trim_capacity();
    EXPECT_EQ(hive.capacity(), 0u);
}

TYPED_TEST(HiveInterfaceTest, ShrinkToFitKeepsTheElements) {
    TypeParam hive(std::from_range, iota(0, 1000));
    erase_if(hive, [](const int v) { return v % 10 != 0; });
    hive.shrink_to_fit();

    std::vector<int> expected;
    for (int v = 0; v < 1000; v += 10) {
        expected.push_back(v);
    }
    EXPECT_EQ(sorted(hive), expected);
    EXPECT_LT(hive.capacity(), 1000u);
    expect_consistent_iteration(hive);
}

TYPED_TEST(HiveInterfaceTest, ClearEmptiesButStaysUsable) {
    TypeParam hive(std::from_range, iota(0, 50));
    hive.clear();
    EXPECT_TRUE(hive.empty());
    EXPECT_EQ(hive.begin(), hive.end());

    hive.insert(5);
    EXPECT_EQ(sorted(hive), std::vector<int>{5});
}

TYPED_TEST(HiveInterfaceTest, SpliceKeepsElementsInPlace) {
    TypeParam a{1, 2, 3};
    TypeParam b{4, 5};
    const int* moved = std::addressof(*b.begin());
    const int value = *moved;

    a.splice(b);
    EXPECT_EQ(sorted(a), (std::vector<int>{1, 2, 3, 4, 5}));
    EXPECT_TRUE(b.empty());
    const auto it = a.get_iterator(moved);
    ASSERT_NE(it, a.end());
    EXPECT_EQ(*it, value);
    expect_consistent_iteration(a);

    a.splice(TypeParam{6});
    EXPECT_EQ(a.size(), 6u);
}

TYPED_TEST(HiveInterfaceTest, SortAndUnique) {
    TypeParam hive{5, 3, 1, 3, 5, 5, 2};
    hive.sort();
    EXPECT_EQ(std::vector<int>(hive.begin(), hive.end()), (std::vector<int>{1, 2, 3, 3, 5, 5, 5}));

    EXPECT_EQ(hive.unique(), 3u);
    EXPECT_EQ(std::vector<int>(hive.begin(), hive.end()), (std::vector<int>{1, 2, 3, 5}));

    hive.sort(std::greater<>());
    EXPECT_EQ(std::vector<int>(hive.begin(), hive.end()), (std::vector<int>{5, 3, 2, 1}));
    EXPECT_EQ(hive.unique([](const int a, const int b) { return a - b == 1; }), 1u); // 2 right after 3
    EXPECT_EQ(std::vector<int>(hive.begin(), hive.end()), (std::vector<int>{5, 3, 1}));
}

TYPED_TEST(HiveInterfaceTest, GetIteratorFindsTheElement) {
    TypeParam hive(std::from_range, iota(0, 500));
    erase_if(hive, [](const int v) { return v % 4 == 0; });
    for (int& value: hive) {
        const auto it = hive.get_iterator(std::addressof(value));
        EXPECT_EQ(std::addressof(*it), std::addressof(value));
    }

    const TypeParam& view = hive;
    const auto it = view.get_iterator(std::addressof(*std::next(view.begin(), 3)));
    EXPECT_EQ(it, std::next(view.begin(), 3));
}

TYPED_TEST(HiveInterfaceTest, Constructors) {
    using Limits = decltype(TypeParam::block_capacity_default_limits());
    const std::vector<int> values = iota(0, 20);

    EXPECT_EQ(sorted(TypeParam(3)), (std::vector<int>{0, 0, 0}));
    EXPECT_EQ(sorted(TypeParam(3, Limits(4, 8))), (std::vector<int>{0, 0, 0}));
    EXPECT_EQ(sorted(TypeParam(3, 7)), (std::vector<int>{7, 7, 7}));
    EXPECT_EQ(sorted(TypeParam(3, 7, Limits(4, 8))), (std::vector<int>{7, 7, 7}));
    EXPECT_EQ(sorted(TypeParam(values.begin(), values.end())), values);
    EXPECT_EQ(sorted(TypeParam(values.begin(), values.end(), Limits(4, 8))), values);
    EXPECT_EQ(sorted(TypeParam(std::from_range, values)), values);
    EXPECT_EQ(sorted(TypeParam(std::from_range, values, Limits(4, 8))), values);
    EXPECT_EQ(sorted(TypeParam({3, 1, 2})), (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(sorted(TypeParam({3, 1, 2}, Limits(4, 8))), (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(TypeParam(Limits(4, 8)).block_capacity_limits().max, 8u);
}

TYPED_TEST(HiveInterfaceTest, CopyAndMove) {
    TypeParam original(std::from_range, iota(0, 100));
    erase_if(original, [](const int v) { return v % 3 == 0; });
    const auto expected = sorted(original);

    TypeParam copy(original);
    EXPECT_EQ(sorted(copy), expected);
    EXPECT_EQ(sorted(original), expected);

    TypeParam moved(std::move(copy));
    EXPECT_EQ(sorted(moved), expected);

    TypeParam assigned{42};
    assigned = original;
    EXPECT_EQ(sorted(assigned), expected);

    TypeParam move_assigned{42};
    move_assigned = std::move(assigned);
    EXPECT_EQ(sorted(move_assigned), expected);
    expect_consistent_iteration(move_assigned);

    move_assigned = {9, 8};
    EXPECT_EQ(sorted(move_assigned), (std::vector<int>{8, 9}));
}

TYPED_TEST(HiveInterfaceTest, AssignAndBulkInsert) {
    TypeParam hive{1, 2, 3};
    hive.assign(2, 7);
    EXPECT_EQ(sorted(hive), (std::vector<int>{7, 7}));
    hive.assign({4, 5});
    EXPECT_EQ(sorted(hive), (std::vector<int>{4, 5}));
    const std::vector<int> values{6, 7, 8};
    hive.assign(values.begin(), values.end());
    EXPECT_EQ(sorted(hive), values);
    hive.assign_range(iota(0, 3));
    EXPECT_EQ(sorted(hive), (std::vector<int>{0, 1, 2}));

    hive.insert(2, 9);
    hive.insert({10, 11});
    hive.insert(values.begin(), values.end());
    hive.insert_range(std::views::iota(20, 22));
    EXPECT_EQ(sorted(hive), (std::vector<int>{0, 1, 2, 6, 7, 8, 9, 9, 10, 11, 20, 21}));
}

TYPED_TEST(HiveInterfaceTest, EraseAndEraseIfFreeFunctions) {
    TypeParam hive{1, 2, 3, 2, 2, 4};
    EXPECT_EQ(erase(hive, 2), 3u);
    EXPECT_EQ(sorted(hive), (std::vector<int>{1, 3, 4}));
    EXPECT_EQ(erase_if(hive, [](const int v) { return v > 2; }), 2u);
    EXPECT_EQ(sorted(hive), std::vector<int>{1});
}

TYPED_TEST(HiveInterfaceTest, Swap) {
    TypeParam a{1, 2};
    TypeParam b{3};
    const int* in_a = std::addressof(*a.begin());
    a.swap(b);
    EXPECT_EQ(sorted(a), std::vector<int>{3});
    EXPECT_EQ(sorted(b), (std::vector<int>{1, 2}));
    EXPECT_NE(b.get_iterator(in_a), b.end()); // the elements went along

    swap(a, b);
    EXPECT_EQ(sorted(a), (std::vector<int>{1, 2}));
}

// ---- scoof::Hive specifics ------------------------------------------------------------------------

namespace {
    /// Counts live instances, to check every constructed element is destroyed exactly once.
    struct Tracked {
        static inline int alive = 0;

        explicit Tracked(const int value): value(value) {
            ++alive;
        }

        Tracked(const Tracked& other): value(other.value) {
            ++alive;
        }

        Tracked(Tracked&& other) noexcept: value(other.value) {
            ++alive;
        }

        Tracked& operator=(const Tracked&) = default;
        Tracked& operator=(Tracked&&) noexcept = default;

        ~Tracked() {
            --alive;
        }

        friend bool operator==(const Tracked&, const Tracked&) = default;
        friend auto operator<=>(const Tracked&, const Tracked&) = default;

        int value;
    };

    /// Throws from its constructor on demand, after scribbling over its storage.
    struct Fragile {
        static inline bool fail = false;

        explicit Fragile(const int v): value(-1) {
            if (fail) {
                throw std::runtime_error("construction failed");
            }
            value = v;
        }

        int value;
        int padding{-1};
    };

    /// Counts the bytes allocated through it.
    class CountingResource final: public std::pmr::memory_resource {
    public:
        std::size_t allocated = 0;

    private:
        void* do_allocate(const std::size_t bytes, const std::size_t alignment) override {
            allocated += bytes;
            return std::pmr::new_delete_resource()->allocate(bytes, alignment);
        }

        void do_deallocate(void* p, const std::size_t bytes, const std::size_t alignment) override {
            std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
        }

        [[nodiscard]]
        bool do_is_equal(const memory_resource& other) const noexcept override {
            return this == &other;
        }
    };
}

TEST(Hive, InvalidLimitsAreRejected) {
    EXPECT_THROW(Hive<int>(HiveLimits(1, 4)), std::length_error);   // below the hard minimum
    EXPECT_THROW(Hive<int>(HiveLimits(10, 5)), std::length_error);  // min above max
    EXPECT_THROW(Hive<int>(HiveLimits(8, 70000)), std::length_error); // above the hard maximum

    Hive<int> hive(HiveLimits(4, 8));
    EXPECT_THROW(hive.reshape(HiveLimits(0, 8)), std::length_error);
    EXPECT_EQ(hive.block_capacity_limits().min, 4u);
}

TEST(Hive, GrowsGeometricallyWithinTheLimits) {
    Hive<int> hive(HiveLimits(4, 64));
    std::vector<std::size_t> capacities;
    for (int i = 0; i < 200; ++i) {
        hive.insert(i);
        if (capacities.empty() || capacities.back() != hive.capacity()) {
            capacities.push_back(hive.capacity());
        }
    }
    // Each new block is as large as the hive so far, up to the maximum block capacity.
    EXPECT_EQ(capacities, (std::vector<std::size_t>{4, 8, 16, 32, 64, 128, 192, 256}));
    expect_consistent_iteration(hive);
}

TEST(Hive, BulkInsertionGrowsGeometricallyToo) {
    Hive<int> hive(HiveLimits(4, 64));
    hive.insert_range(iota(0, 300)); // into an empty hive: exactly what is needed
    EXPECT_EQ(hive.capacity(), 300u);

    Hive<int> small(HiveLimits(4, 64));
    for (int i = 0; i < 20; ++i) {
        small.insert_range(iota(0, 3)); // short ranges still get blocks as large as the hive
    }
    EXPECT_EQ(small.size(), 60u);
    EXPECT_LE(small.capacity(), 2 * small.size());

    Hive<int> reserved(HiveLimits(4, 64));
    reserved.reserve(10);
    EXPECT_EQ(reserved.capacity(), 10u); // reserve() itself is exact
}

TEST(Hive, EmptiedBlockIsKeptForReuse) {
    Hive<int> hive(std::from_range, iota(0, 12), HiveLimits(4, 4));
    const auto middle = std::next(hive.cbegin(), 4);
    hive.erase(middle, std::next(middle, 4)); // the whole middle block
    EXPECT_EQ(sorted(hive), (std::vector<int>{0, 1, 2, 3, 8, 9, 10, 11}));
    expect_consistent_iteration(hive);
    EXPECT_EQ(hive.capacity(), 12u);

    hive.insert_range(iota(20, 24));
    EXPECT_EQ(hive.capacity(), 12u);
    hive.trim_capacity();
    EXPECT_EQ(hive.capacity(), 12u); // nothing left to trim
}

TEST(Hive, SpliceRejectsBlocksOutsideTheLimits) {
    Hive<int> a(HiveLimits(4, 4));
    Hive<int> b(std::from_range, iota(0, 8), HiveLimits(8, 8));
    EXPECT_THROW(a.splice(b), std::length_error);
    EXPECT_EQ(b.size(), 8u);
    EXPECT_TRUE(a.empty());
}

TEST(Hive, SpliceKeepsIteratorsValidAndOrdered) {
    Hive<int> a(std::from_range, iota(0, 10), HiveLimits(4, 4));
    Hive<int> b(std::from_range, iota(10, 20), HiveLimits(4, 4));
    erase_if(b, [](const int v) { return v % 2 == 0; });
    const auto from_b = b.begin();
    const int value = *from_b;

    a.splice(b);
    EXPECT_EQ(*from_b, value);
    EXPECT_LT(a.begin(), from_b);
    EXPECT_EQ(std::next(from_b, 5), a.end());

    a.insert_range(iota(100, 103)); // reuses b's erased slots
    EXPECT_EQ(a.size(), 18u);
    expect_consistent_iteration(a);
}

TEST(Hive, LargestBlocksUseTheWholeSkipfield) {
    const std::size_t max = Hive<char>::block_capacity_hard_limits().max;
    Hive<char> hive(HiveLimits(max, max));
    hive.insert(max, 'x');
    EXPECT_EQ(hive.capacity(), max);

    // Leave only the first and the last slot, then refill the whole run between them.
    hive.erase(std::next(hive.cbegin()), std::prev(hive.cend()));
    EXPECT_EQ(hive.size(), 2u);
    EXPECT_EQ(std::distance(hive.begin(), hive.end()), 2);
    EXPECT_EQ(std::distance(hive.rbegin(), hive.rend()), 2);

    hive.insert(max - 2, 'y');
    EXPECT_EQ(hive.capacity(), max);
    EXPECT_EQ(std::ranges::count(hive, 'y'), static_cast<std::ptrdiff_t>(max - 2));
}

TEST(Hive, RandomOperationsMatchAReference) {
    std::mt19937 rng(20261002);
    Hive<int> hive(HiveLimits(4, 16));
    std::vector<std::pair<int*, int>> live; // address and value of every element
    std::multiset<int> reference;
    int next_value = 0;

    for (int step = 0; step < 20000; ++step) {
        const bool insert = live.empty() || rng() % 100 < (step < 10000 ? 60u : 40u);
        if (insert) {
            const int value = next_value++;
            live.emplace_back(std::addressof(*hive.insert(value)), value);
            reference.insert(value);
        } else {
            const std::size_t pick = rng() % live.size();
            const auto [address, value] = live[pick];
            hive.erase(hive.get_iterator(address));
            reference.erase(reference.find(value));
            live[pick] = live.back();
            live.pop_back();
        }

        if (step % 997 == 0) {
            ASSERT_EQ(hive.size(), reference.size());
            ASSERT_EQ(sorted(hive), std::vector<int>(reference.begin(), reference.end()));
            expect_consistent_iteration(hive);
            expect_for_each_matches_iteration(hive);
            for (const auto& [address, value]: live) {
                ASSERT_EQ(*address, value);
            }
        }
    }

    hive.shrink_to_fit();
    EXPECT_EQ(sorted(hive), std::vector<int>(reference.begin(), reference.end()));
    expect_consistent_iteration(hive);
    expect_for_each_matches_iteration(hive);
}

TEST(Hive, ForEachOnEmptyHiveCallsNothing) {
    Hive<int> hive(HiveLimits(8, 8));
    hive.for_each([](int) { FAIL(); });

    hive.insert_range(iota(0, 20));
    hive.erase(hive.cbegin(), hive.cend()); // blocks kept, but none in iteration order
    hive.for_each([](int) { FAIL(); });
    std::as_const(hive).for_each([](int) { FAIL(); });
}

TEST(Hive, DenseAndSparseBlocksIterateAlike) {
    // Five blocks of 8: untouched, first slot erased, last slot erased, a run in the middle, untouched.
    Hive<int> hive(std::from_range, iota(0, 40), HiveLimits(8, 8));
    erase_if(hive, [](const int v) { return v == 8 || v == 23 || (v >= 26 && v <= 29); });

    std::vector<int> expected = iota(0, 40);
    std::erase_if(expected, [](const int v) { return v == 8 || v == 23 || (v >= 26 && v <= 29); });
    EXPECT_EQ(std::vector<int>(hive.begin(), hive.end()), expected);
    expect_consistent_iteration(hive);
    expect_for_each_matches_iteration(hive);

    // Refilling the erased slots makes every block dense again.
    hive.insert(6, -1);
    EXPECT_EQ(hive.capacity(), 40u);
    EXPECT_EQ(std::ranges::count(hive, -1), 6);
    expect_consistent_iteration(hive);
    expect_for_each_matches_iteration(hive);
}

TEST(Hive, ForEachCanModifyElements) {
    Hive<int> hive(std::from_range, iota(0, 30), HiveLimits(8, 8));
    erase_if(hive, [](const int v) { return v % 7 == 0; });
    hive.for_each([](int& value) { value *= 10; });

    std::vector<int> expected = iota(0, 30);
    std::erase_if(expected, [](const int v) { return v % 7 == 0; });
    std::ranges::for_each(expected, [](int& value) { value *= 10; });
    EXPECT_EQ(sorted(hive), expected);
}

TEST(Hive, EveryElementIsDestroyedOnce) {
    {
        Hive<Tracked> hive(HiveLimits(4, 8));
        for (int i = 0; i < 100; ++i) {
            hive.emplace(i);
        }
        erase_if(hive, [](const Tracked& t) { return t.value % 3 == 0; });
        EXPECT_EQ(Tracked::alive, 66);

        Hive<Tracked> copy(hive);
        EXPECT_EQ(Tracked::alive, 132);
        copy.sort();
        copy.unique();
        copy.reshape(HiveLimits(16, 32));
        copy.reshape(HiveLimits(4, 8)); // back into the limits of `hive`, so it can be spliced
        copy.shrink_to_fit();
        EXPECT_EQ(Tracked::alive, 132);

        hive.splice(copy);
        EXPECT_EQ(Tracked::alive, 132);
        hive.erase(hive.begin(), std::next(hive.begin(), 32));
        EXPECT_EQ(Tracked::alive, 100);

        Hive<Tracked> other(HiveLimits(4, 8));
        other.emplace(1);
        other = std::move(hive);
        EXPECT_EQ(Tracked::alive, 100);
        other.clear();
        EXPECT_EQ(Tracked::alive, 0);
        other.emplace(5);
    }
    EXPECT_EQ(Tracked::alive, 0);
}

TEST(Hive, ThrowingConstructorLeavesTheHiveIntact) {
    Hive<Fragile> hive(HiveLimits(4, 4));
    for (int i = 0; i < 8; ++i) {
        hive.emplace(i);
    }
    hive.erase(std::next(hive.cbegin(), 2), std::next(hive.cbegin(), 5)); // an erased run to reuse

    Fragile::fail = true;
    EXPECT_THROW(hive.emplace(100), std::runtime_error);
    EXPECT_THROW(hive.emplace(101), std::runtime_error);
    Fragile::fail = false;
    EXPECT_EQ(hive.size(), 5u);

    for (int i = 100; i < 108; ++i) {
        hive.emplace(i); // fills the erased run (free list intact), then appends a block
    }
    EXPECT_EQ(hive.size(), 13u);
    std::vector<int> values;
    for (const Fragile& f: hive) {
        values.push_back(f.value);
    }
    std::ranges::sort(values);
    EXPECT_EQ(values, (std::vector<int>{0, 1, 5, 6, 7, 100, 101, 102, 103, 104, 105, 106, 107}));

    Fragile::fail = true;
    const auto capacity = hive.capacity();
    EXPECT_THROW(hive.emplace(200), std::runtime_error); // needed a new block
    Fragile::fail = false;
    EXPECT_EQ(hive.size(), 13u);
    EXPECT_GE(hive.capacity(), capacity); // the new block is kept for later
}

TEST(Hive, MoveOnlyElements) {
    Hive<std::unique_ptr<int>> hive;
    for (int i = 0; i < 20; ++i) {
        hive.insert(std::make_unique<int>(19 - i));
    }
    erase_if(hive, [](const std::unique_ptr<int>& p) { return *p % 2 == 0; });
    hive.sort([](const auto& a, const auto& b) { return *a < *b; });

    std::vector<int> values;
    for (const auto& p: hive) {
        values.push_back(*p);
    }
    EXPECT_EQ(values, (std::vector<int>{1, 3, 5, 7, 9, 11, 13, 15, 17, 19}));
    hive.reshape(HiveLimits(2, 4));
    EXPECT_EQ(hive.size(), 10u);
}

TEST(Hive, PmrHiveAllocatesFromItsResource) {
    CountingResource resource;
    scoof::pmr::Hive<int> hive(&resource);
    hive.insert_range(iota(0, 100));
    EXPECT_GT(resource.allocated, 0u);
    EXPECT_EQ(hive.get_allocator().resource(), &resource);

    const scoof::pmr::Hive<int> copy(hive); // select_on_container_copy_construction: the default resource
    EXPECT_EQ(copy.get_allocator().resource(), std::pmr::get_default_resource());

    CountingResource other;
    scoof::pmr::Hive<int> elsewhere(std::move(hive), &other); // unequal allocators: elements are moved
    EXPECT_EQ(sorted(elsewhere), iota(0, 100));
    EXPECT_GT(other.allocated, 0u);

    scoof::pmr::Hive<int> target(&other);
    target = std::move(elsewhere); // equal resources: the blocks are taken over
    EXPECT_EQ(sorted(target), iota(0, 100));
}

TEST(Hive, DeductionGuides) {
    const std::vector<int> values{1, 2, 3};
    const Hive from_iterators(values.begin(), values.end());
    const Hive from_range(std::from_range, values);
    const Hive with_limits(values.begin(), values.end(), HiveLimits(4, 8));
    static_assert(std::same_as<std::remove_const_t<decltype(from_iterators)>, Hive<int>>);
    static_assert(std::same_as<std::remove_const_t<decltype(from_range)>, Hive<int>>);
    static_assert(std::same_as<std::remove_const_t<decltype(with_limits)>, Hive<int>>);
    EXPECT_EQ(from_range.size(), 3u);
}

// ---- Regressions from the review ------------------------------------------------------------------

namespace {
    /// Copying throws on demand; its move may throw too (not noexcept), so a hive copies it when relocating.
    struct CopyThrows {
        static inline bool fail = false;

        explicit CopyThrows(const int value): value(value) {}

        CopyThrows(const CopyThrows& other): value(other.value) {
            if (fail) {
                throw std::runtime_error("copy failed");
            }
        }

        CopyThrows(CopyThrows&& other): value(other.value) {} // NOLINT: deliberately not noexcept
        CopyThrows& operator=(const CopyThrows&) = default;
        CopyThrows& operator=(CopyThrows&&) = default;

        int value;
    };

    std::vector<int> values_of(const Hive<CopyThrows>& hive) {
        std::vector<int> result;
        for (const CopyThrows& item: hive) {
            result.push_back(item.value);
        }
        std::ranges::sort(result);
        return result;
    }
}

TEST(Hive, HugeBulkInsertionThrowsInsteadOfOverflowing) {
    Hive<int> hive{1};
    constexpr std::size_t huge = std::numeric_limits<std::size_t>::max();
    EXPECT_THROW(hive.insert(huge, 2), std::length_error); // _size + n used to wrap around to 0
    EXPECT_THROW(hive.reserve(huge), std::length_error);
    EXPECT_EQ(hive.size(), 1u);
}

TEST(Hive, FailedShrinkToFitHasNoEffect) {
    Hive<CopyThrows> hive(HiveLimits(4, 64));
    for (int i = 0; i < 200; ++i) {
        hive.emplace(i);
    }
    hive.erase(std::next(hive.cbegin(), 10), hive.cend());
    hive.reserve(hive.capacity() + 64); // a reserved block, which used to be freed before the throw
    const auto capacity = hive.capacity();

    CopyThrows::fail = true;
    EXPECT_THROW(hive.shrink_to_fit(), std::runtime_error);
    CopyThrows::fail = false;
    EXPECT_EQ(hive.capacity(), capacity);
    EXPECT_EQ(values_of(hive), iota(0, 10));

    hive.shrink_to_fit();
    EXPECT_LT(hive.capacity(), capacity);
    EXPECT_EQ(values_of(hive), iota(0, 10));
}

TEST(Hive, FailedReshapeHasNoEffect) {
    Hive<CopyThrows> hive(HiveLimits(4, 8));
    for (int i = 0; i < 20; ++i) {
        hive.emplace(i);
    }
    hive.reserve(hive.capacity() + 8);
    const auto capacity = hive.capacity();

    CopyThrows::fail = true;
    EXPECT_THROW(hive.reshape(HiveLimits(16, 32)), std::runtime_error);
    CopyThrows::fail = false;
    EXPECT_EQ(hive.block_capacity_limits().min, 4u);
    EXPECT_EQ(hive.capacity(), capacity);
    EXPECT_EQ(values_of(hive), iota(0, 20));
}

TEST(Hive, ReshapeWithinTheBlocksKeepsElementsInPlace) {
    Hive<int> hive(std::from_range, iota(0, 40), HiveLimits(8, 16));
    const int* first = std::addressof(*hive.begin());
    hive.reserve(hive.capacity() + 16);

    hive.reshape(HiveLimits(4, 64)); // every block still fits: nothing moves
    EXPECT_EQ(std::addressof(*hive.begin()), first);
    EXPECT_EQ(hive.block_capacity_limits().max, 64u);
}

TEST(Hive, SortMatchesStdSort) {
    std::mt19937 rng(7);
    Hive<int> hive(HiveLimits(4, 32));
    for (int i = 0; i < 2000; ++i) {
        hive.insert(static_cast<int>(rng() % 300)); // plenty of duplicates
    }
    erase_if(hive, [](const int v) { return v % 5 == 0; });
    std::vector<int> expected(hive.begin(), hive.end());
    std::ranges::sort(expected);

    std::vector<const int*> addresses;
    for (const int& value: hive) {
        addresses.push_back(std::addressof(value));
    }
    hive.sort();
    EXPECT_EQ(std::vector<int>(hive.begin(), hive.end()), expected);
    std::size_t i = 0;
    for (const int& value: hive) {
        EXPECT_EQ(std::addressof(value), addresses[i++]); // values moved, slots did not
    }
}

TEST(Hive, ThrowingComparatorLeavesTheOrderAlone) {
    Hive<int> hive(std::from_range, std::vector<int>{5, 1, 4, 2, 3});
    const std::vector<int> before(hive.begin(), hive.end());
    int calls = 0;
    EXPECT_THROW(hive.sort([&](const int a, const int b) {
        if (++calls == 3) {
            throw std::runtime_error("comparison failed");
        }
        return a < b;
    }), std::runtime_error);
    EXPECT_EQ(std::vector<int>(hive.begin(), hive.end()), before);
}

TEST(Hive, SortMovesOnlyWhatItMust) {
    Hive<Tracked> hive;
    for (int i = 0; i < 6; ++i) {
        hive.emplace(i);
    }
    const int alive = Tracked::alive;
    hive.sort(); // already sorted: no cycle to apply
    EXPECT_EQ(Tracked::alive, alive);
    hive.sort(std::greater<>());
    EXPECT_EQ(Tracked::alive, alive); // the single temporary is gone again
    std::vector<int> values;
    for (const Tracked& t: hive) {
        values.push_back(t.value);
    }
    EXPECT_EQ(values, (std::vector<int>{5, 4, 3, 2, 1, 0}));
}

TEST(Hive, EraseEverythingKeepsTheBlocks) {
    Hive<int> hive(std::from_range, iota(0, 100), HiveLimits(8, 16));
    const auto capacity = hive.capacity();
    const auto after = hive.erase(hive.cbegin(), hive.cend());
    EXPECT_EQ(after, hive.end());
    EXPECT_TRUE(hive.empty());
    EXPECT_EQ(hive.capacity(), capacity);
    hive.insert_range(iota(0, 100));
    EXPECT_EQ(hive.capacity(), capacity);
}

TEST(Hive, CopyAndMoveAcrossAllocatorsKeepEveryElement) {
    CountingResource first;
    CountingResource second;
    scoof::pmr::Hive<int> source(std::from_range, iota(0, 300), HiveLimits(4, 16), &first);
    erase_if(source, [](const int v) { return v % 3 == 0; });

    scoof::pmr::Hive<int> copy(source, &second);
    EXPECT_EQ(sorted(copy), sorted(source));
    EXPECT_EQ(copy.block_capacity_limits().max, 16u);

    scoof::pmr::Hive<int> target(&second);
    target = std::move(source); // unequal resources: element-wise
    EXPECT_EQ(sorted(target), sorted(copy));
    EXPECT_TRUE(source.empty());
}

TEST(Hive, StatelessAllocatorTakesNoSpace) {
    // std::allocator adds nothing (SCOOF_NO_UNIQUE_ADDRESS); a pointer-sized stateful one adds its pointer.
    static_assert(sizeof(Hive<int>) + sizeof(void*) == sizeof(scoof::pmr::Hive<int>));
    static_assert(sizeof(scoof::MultiHive<int, double, char>) == 3 * sizeof(Hive<int>));
}
