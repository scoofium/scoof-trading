#include <gtest/gtest.h>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <memory_resource>
#include <random>
#include <ranges>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "../lib/tools/MultiHive.h"

using scoof::HiveLimits;

namespace {
    struct Quote {
        int px;

        friend bool operator==(const Quote&, const Quote&) = default;
    };

    struct Trade {
        int qty;

        friend bool operator==(const Trade&, const Trade&) = default;
        friend auto operator<=>(const Trade&, const Trade&) = default;
    };

    using Multi = scoof::MultiHive<Quote, Trade, std::string>;

    std::string describe(const Quote& q) {
        return std::format("q{}", q.px);
    }

    std::string describe(const Trade& t) {
        return std::format("t{}", t.qty);
    }

    std::string describe(const std::string& s) {
        return "s" + s;
    }

    /// Every element, described, in iteration order.
    template<typename M>
    std::vector<std::string> walk(const M& multi) {
        std::vector<std::string> result;
        for (const auto item: multi) {
            result.push_back(item.visit([](const auto& element) { return describe(element); }));
        }
        return result;
    }

    /// The same, sorted within each type, since the order inside a Hive is unspecified.
    template<typename M>
    std::vector<std::string> contents(const M& multi) {
        std::vector<std::string> result;
        multi.for_each([&](const auto& element) { result.push_back(describe(element)); });
        std::ranges::sort(result);
        return result;
    }

    std::vector<std::string> sorted(std::vector<std::string> values) {
        std::ranges::sort(values);
        return values;
    }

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

// ---- Types and concepts ---------------------------------------------------------------------------

TEST(MultiHive, ModelsTheRangeConcepts) {
    static_assert(std::ranges::bidirectional_range<Multi>);
    static_assert(std::ranges::bidirectional_range<const Multi>);
    static_assert(std::ranges::common_range<Multi>);
    static_assert(std::ranges::sized_range<Multi>);
    static_assert(std::bidirectional_iterator<Multi::iterator>);
    static_assert(std::bidirectional_iterator<Multi::const_iterator>);
    static_assert(std::totally_ordered<Multi::iterator>);
    static_assert(std::convertible_to<Multi::iterator, Multi::const_iterator>);
    static_assert(!std::convertible_to<Multi::const_iterator, Multi::iterator>);
    static_assert(std::convertible_to<Multi::reference, Multi::const_reference>);
    static_assert(std::same_as<Multi::hive_type<Trade>, scoof::Hive<Trade>>);
    static_assert(std::is_nothrow_move_constructible_v<Multi>);
}

// ---- Insertion and per-type access ----------------------------------------------------------------

TEST(MultiHive, InsertGoesToTheHiveOfItsType) {
    Multi multi;
    EXPECT_TRUE(multi.empty());

    const auto quote = multi.insert(Quote{1});
    const auto trade = multi.emplace<Trade>(2);
    const std::string text = "x";
    multi.insert(text);
    multi.emplace<Quote>(3);

    static_assert(std::same_as<decltype(quote), const scoof::Hive<Quote>::iterator>);
    EXPECT_EQ(quote->px, 1);
    EXPECT_EQ(trade->qty, 2);
    EXPECT_EQ(multi.size(), 4u);
    EXPECT_EQ(multi.size<Quote>(), 2u);
    EXPECT_EQ(multi.size<Trade>(), 1u);
    EXPECT_FALSE(multi.empty<std::string>());
    EXPECT_EQ(multi.hive<Quote>().size(), 2u);
}

TEST(MultiHive, InsertsVariantsAndRanges) {
    Multi multi;
    const auto it = multi.insert(std::variant<Quote, Trade, std::string>(Trade{5}));
    EXPECT_TRUE((*it).is<Trade>());
    multi.insert(std::variant<Quote, Trade, std::string>("moved"));

    const std::vector<std::variant<Quote, Trade, std::string>> mixed{Quote{1}, std::string("a"), Trade{2}};
    multi.insert_range(mixed);
    multi.insert_range(std::vector<Quote>{{7}, {8}});
    EXPECT_EQ(contents(multi), sorted({"q1", "q7", "q8", "t5", "t2", "smoved", "sa"}));

    const Multi listed{Quote{1}, Trade{2}, std::string("b")};
    EXPECT_EQ(walk(listed), (std::vector<std::string>{"q1", "t2", "sb"}));
    const Multi ranged(std::from_range, mixed);
    EXPECT_EQ(walk(ranged), (std::vector<std::string>{"q1", "t2", "sa"}));
}

TEST(MultiHive, ElementsNeverMove) {
    Multi multi;
    std::vector<const Quote*> quotes;
    std::vector<const std::string*> strings;
    for (int i = 0; i < 500; ++i) {
        quotes.push_back(std::addressof(*multi.insert(Quote{i})));
        strings.push_back(std::addressof(*multi.insert(std::to_string(i))));
        multi.insert(Trade{i});
    }
    erase_if(multi, [](const auto& element) {
        if constexpr (std::same_as<std::remove_cvref_t<decltype(element)>, Trade>) {
            return true;
        } else {
            return false;
        }
    });
    for (int i = 0; i < 500; ++i) {
        multi.insert(Trade{-i});
    }

    for (int i = 0; i < 500; ++i) {
        EXPECT_EQ(quotes[static_cast<std::size_t>(i)]->px, i);
        EXPECT_EQ(*strings[static_cast<std::size_t>(i)], std::to_string(i));
    }
    EXPECT_EQ(multi.size<Trade>(), 500u);
}

// ---- Whole-container iteration --------------------------------------------------------------------

TEST(MultiHive, IteratesTypeByTypeInTheOrderOfTheTypes) {
    Multi multi;
    multi.insert(std::string("a"));
    multi.insert(Trade{1});
    multi.insert(Quote{2});
    multi.insert(Trade{3});

    EXPECT_EQ(contents(multi), sorted({"sa", "t1", "q2", "t3"}));
    const auto order = walk(multi);
    ASSERT_EQ(order.size(), 4u);
    EXPECT_EQ(order[0], "q2");
    EXPECT_EQ(sorted({order[1], order[2]}), (std::vector<std::string>{"t1", "t3"}));
    EXPECT_EQ(order[3], "sa");
    EXPECT_EQ(std::ranges::distance(multi), 4);
}

TEST(MultiHive, IterationSkipsEmptyTypes) {
    Multi multi;
    EXPECT_EQ(multi.begin(), multi.end());
    EXPECT_EQ(multi.rbegin(), multi.rend());

    multi.insert(Trade{1}); // first and last types empty
    EXPECT_EQ(walk(multi), std::vector<std::string>{"t1"});
    EXPECT_EQ(std::next(multi.begin()), multi.end());
    EXPECT_EQ(std::ranges::prev(multi.end()), multi.begin());

    multi.clear();
    multi.insert(Quote{1});
    multi.insert(std::string("z")); // middle type empty
    EXPECT_EQ(walk(multi), (std::vector<std::string>{"q1", "sz"}));

    multi.clear();
    multi.insert(std::string("only")); // only the last type
    EXPECT_EQ(walk(multi), std::vector<std::string>{"sonly"});
    EXPECT_EQ(*multi.begin(), Multi::reference(*multi.hive<std::string>().begin()));
}

TEST(MultiHive, ReverseIterationMirrorsForward) {
    Multi multi;
    for (int i = 0; i < 50; ++i) {
        multi.insert(Quote{i});
        if (i % 3 == 0) {
            multi.insert(std::to_string(i));
        }
    }
    std::vector<std::string> backward;
    for (auto it = multi.crbegin(); it != multi.crend(); ++it) {
        backward.push_back((*it).visit([](const auto& element) { return describe(element); }));
    }
    std::ranges::reverse(backward);
    EXPECT_EQ(backward, walk(multi));
}

TEST(MultiHive, IteratorsAreOrderedLikeTheIteration) {
    Multi multi{Quote{1}, Quote{2}, Trade{3}, std::string("4")};
    for (auto it = multi.begin(), next = std::next(it); next != multi.end(); ++it, ++next) {
        EXPECT_LT(it, next);
    }
    const Multi::const_iterator first = multi.begin();
    EXPECT_EQ(first, multi.begin());
    EXPECT_LT(first, multi.end());
}

TEST(MultiHive, RefReadsTheElement) {
    Multi multi{Trade{9}};
    const Multi::reference ref = *multi.begin();
    EXPECT_EQ(ref.index(), 1u);
    EXPECT_TRUE(ref.is<Trade>());
    EXPECT_FALSE(ref.is<Quote>());
    EXPECT_EQ(ref.get_if<Quote>(), nullptr);
    EXPECT_THROW(static_cast<void>(ref.get<Quote>()), std::bad_variant_access);

    ref.get<Trade>().qty = 10; // a mutable Ref writes through
    EXPECT_EQ(multi.hive<Trade>().begin()->qty, 10);
    ref.visit([](auto& element) {
        if constexpr (std::same_as<std::remove_cvref_t<decltype(element)>, Trade>) {
            element.qty = 11;
        }
    });
    EXPECT_EQ(ref.get_if<Trade>()->qty, 11);

    const Multi::const_reference view = ref;
    EXPECT_EQ(view, ref); // same element
    static_assert(std::same_as<decltype(view.get<Trade>()), const Trade&>);
}

TEST(MultiHive, ForEachVisitsEveryElementWithItsType) {
    Multi multi{Quote{1}, Trade{2}, std::string("x"), Quote{3}};
    int quotes = 0, trades = 0, strings = 0;
    multi.for_each([&]<typename T>(T& element) {
        if constexpr (std::same_as<T, Quote>) {
            quotes += element.px;
        } else if constexpr (std::same_as<T, Trade>) {
            trades += element.qty;
        } else {
            strings += static_cast<int>(element.size());
        }
    });
    EXPECT_EQ(quotes, 4);
    EXPECT_EQ(trades, 2);
    EXPECT_EQ(strings, 1);
}

// ---- Erasure --------------------------------------------------------------------------------------

TEST(MultiHive, TypedEraseStaysInItsHive) {
    Multi multi{Quote{1}, Quote{2}, Trade{3}};
    auto it = multi.hive<Quote>().begin();
    it = multi.erase(it);
    static_assert(std::same_as<decltype(it), scoof::Hive<Quote>::iterator>);
    ASSERT_NE(it, multi.hive<Quote>().end());
    it = multi.erase(it);
    EXPECT_EQ(it, multi.hive<Quote>().end()); // does not run on into the trades
    EXPECT_EQ(multi.size(), 1u);
}

TEST(MultiHive, EraseReturnsTheNextElementAcrossTypes) {
    Multi multi{Quote{1}, Trade{2}, Trade{3}, std::string("s")};
    std::size_t visited = 0;
    for (auto it = multi.begin(); it != multi.end();) {
        ++visited;
        it = (*it).is<Trade>() ? std::next(it) : multi.erase(it);
    }
    EXPECT_EQ(visited, 4u);
    EXPECT_EQ(contents(multi), sorted({"t2", "t3"}));
}

TEST(MultiHive, EraseRange) {
    Multi multi;
    for (int i = 0; i < 10; ++i) {
        multi.insert(Quote{i});
        multi.insert(Trade{i});
        multi.insert(std::to_string(i));
    }
    const auto from = std::next(multi.cbegin(), 5);
    const auto to = std::next(multi.cbegin(), 25); // spans all three types
    const auto after = multi.erase(from, to);
    EXPECT_EQ(multi.size(), 10u);
    EXPECT_EQ(std::distance(multi.begin(), after), 5);

    multi.erase(std::next(multi.cbegin(), 7), multi.cend());
    EXPECT_EQ(multi.size(), 7u);
    const auto none = multi.erase(multi.cbegin(), multi.cbegin()); // empty range
    EXPECT_EQ(none, multi.begin());

    const auto all = multi.erase(multi.cbegin(), multi.cend());
    EXPECT_EQ(all, multi.end());
    EXPECT_TRUE(multi.empty());
}

TEST(MultiHive, EraseIfAndEraseFreeFunctions) {
    Multi multi{Quote{1}, Quote{2}, Trade{2}, std::string("2"), std::string("3")};
    const auto removed = erase_if(multi, [](const auto& element) { return describe(element).ends_with("2"); });
    EXPECT_EQ(removed, 3u);
    EXPECT_EQ(contents(multi), sorted({"q1", "s3"}));

    EXPECT_EQ(erase(multi, Quote{1}), 1u);
    EXPECT_EQ(erase(multi, std::string("nope")), 0u);
    EXPECT_EQ(contents(multi), std::vector<std::string>{"s3"});
}

// ---- Container operations -------------------------------------------------------------------------

TEST(MultiHive, CopyMoveAndSwap) {
    Multi original{Quote{1}, Trade{2}, std::string("x")};
    Multi copy(original);
    EXPECT_EQ(contents(copy), contents(original));

    const Quote* address = std::addressof(*original.hive<Quote>().begin());
    Multi moved(std::move(original));
    EXPECT_EQ(std::addressof(*moved.hive<Quote>().begin()), address); // blocks taken over

    Multi other{Trade{7}};
    swap(moved, other);
    EXPECT_EQ(contents(moved), std::vector<std::string>{"t7"});
    EXPECT_EQ(contents(other), sorted({"q1", "t2", "sx"}));

    moved = copy;
    EXPECT_EQ(contents(moved), contents(copy));
}

TEST(MultiHive, SpliceMovesEveryTypeWithoutCopying) {
    Multi a{Quote{1}};
    Multi b{Quote{2}, Trade{3}, std::string("s")};
    const std::string* text = std::addressof(*b.hive<std::string>().begin());

    a.splice(b);
    EXPECT_TRUE(b.empty());
    EXPECT_EQ(contents(a), sorted({"q1", "q2", "t3", "ss"}));
    EXPECT_EQ(a.get_iterator(text), a.hive<std::string>().begin());
}

TEST(MultiHive, LimitsCapacityAndShrinking) {
    Multi multi(HiveLimits(4, 8));
    EXPECT_EQ(multi.block_capacity_limits<Trade>().max, 8u);
    multi.reserve<Quote>(10);
    EXPECT_GE(multi.capacity<Quote>(), 10u);
    EXPECT_EQ(multi.capacity<Trade>(), 0u);
    EXPECT_EQ(multi.capacity(), multi.capacity<Quote>());

    multi.trim_capacity();
    EXPECT_EQ(multi.capacity(), 0u);

    for (int i = 0; i < 100; ++i) {
        multi.insert(Trade{i});
    }
    erase_if(multi, [](const auto&) { return true; });
    multi.insert(Trade{1});
    multi.shrink_to_fit();
    EXPECT_LT(multi.capacity(), 100u);

    multi.reshape(HiveLimits(16, 32));
    EXPECT_EQ(multi.block_capacity_limits<std::string>().min, 16u);
    EXPECT_EQ(contents(multi), std::vector<std::string>{"t1"});
    EXPECT_EQ(Multi::block_capacity_hard_limits().max, scoof::Hive<int>::block_capacity_hard_limits().max);
}

TEST(MultiHive, SortAndUniquePerType) {
    Multi multi{Trade{3}, Trade{1}, Trade{3}, Trade{2}, Quote{9}};
    multi.sort<Trade>();
    EXPECT_EQ(multi.unique<Trade>(), 1u);
    std::vector<int> quantities;
    for (const Trade& t: multi.hive<Trade>()) {
        quantities.push_back(t.qty);
    }
    EXPECT_EQ(quantities, (std::vector<int>{1, 2, 3}));
    multi.sort<Trade>(std::greater<>());
    EXPECT_EQ(multi.hive<Trade>().begin()->qty, 3);
}

TEST(MultiHive, PmrMultiHiveAllocatesFromItsResource) {
    CountingResource resource;
    scoof::pmr::MultiHive<Quote, std::pmr::string> multi(&resource);
    multi.insert(Quote{1});
    multi.emplace<std::pmr::string>("a string long enough to leave the small buffer");
    EXPECT_GT(resource.allocated, 0u);
    EXPECT_EQ(multi.get_allocator().resource(), &resource);
    EXPECT_EQ(multi.hive<std::pmr::string>().begin()->get_allocator().resource(), &resource); // uses-allocator construction
}

// ---- Randomized -----------------------------------------------------------------------------------

TEST(MultiHive, RandomOperationsMatchAReference) {
    std::mt19937 rng(42);
    scoof::MultiHive<Quote, Trade> multi(HiveLimits(4, 16));
    std::map<std::size_t, std::multiset<int>> reference; // by type index
    std::vector<std::pair<std::size_t, const void*>> live;

    for (int step = 0; step < 10000; ++step) {
        if (live.empty() || rng() % 100 < 55) {
            const int value = step;
            if (rng() % 2 == 0) {
                live.emplace_back(0, std::addressof(*multi.insert(Quote{value})));
                reference[0].insert(value);
            } else {
                live.emplace_back(1, std::addressof(*multi.insert(Trade{value})));
                reference[1].insert(value);
            }
        } else {
            const std::size_t pick = rng() % live.size();
            const auto [type, address] = live[pick];
            if (type == 0) {
                const auto* quote = static_cast<const Quote*>(address);
                reference[0].erase(reference[0].find(quote->px));
                multi.erase(multi.get_iterator(quote));
            } else {
                const auto* trade = static_cast<const Trade*>(address);
                reference[1].erase(reference[1].find(trade->qty));
                multi.erase(multi.get_iterator(trade));
            }
            live[pick] = live.back();
            live.pop_back();
        }

        if (step % 499 == 0) {
            std::map<std::size_t, std::multiset<int>> seen;
            std::size_t count = 0;
            for (const auto item: multi) {
                ++count;
                if (const Quote* q = item.get_if<Quote>()) {
                    seen[0].insert(q->px);
                } else {
                    seen[1].insert(item.get<Trade>().qty);
                }
            }
            ASSERT_EQ(count, multi.size());
            ASSERT_EQ(seen[0], reference[0]);
            ASSERT_EQ(seen[1], reference[1]);
            ASSERT_EQ(static_cast<std::size_t>(std::distance(multi.rbegin(), multi.rend())), multi.size());
        }
    }
}

// ---- Regressions from the review ------------------------------------------------------------------

namespace {
    template<int N>
    struct Tag {
        int value;
    };

    /// Five types, so whole runs of them can be empty.
    using Wide = scoof::MultiHive<Tag<0>, Tag<1>, Tag<2>, Tag<3>, Tag<4>>;

    std::vector<int> values_of(const Wide& multi) {
        std::vector<int> result;
        multi.for_each([&](const auto& tag) { result.push_back(tag.value); });
        return result;
    }
}

TEST(MultiHive, WorksInsideAllocatorAwareContainers) {
    CountingResource resource;
    std::pmr::vector<scoof::pmr::MultiHive<Quote, Trade>> multis(&resource);
    multis.emplace_back(); // gets the vector's resource, via uses-allocator construction
    multis.back().insert(Quote{1});
    multis.push_back(multis.front()); // the allocator-extended copy constructor used to be missing
    for (int i = 0; i < 10; ++i) {
        multis.emplace_back(); // reallocations move the elements with the allocator-extended move
    }
    EXPECT_EQ(multis[1].size<Quote>(), 1u);
    EXPECT_EQ(multis[1].get_allocator().resource(), &resource);
    EXPECT_EQ(multis[0].hive<Quote>().begin()->px, 1);
}

TEST(MultiHive, AllocatorExtendedCopyAndMove) {
    CountingResource first;
    CountingResource second;
    scoof::pmr::MultiHive<Quote, Trade> source({Quote{1}, Trade{2}}, HiveLimits(4, 8), &first);

    const scoof::pmr::MultiHive<Quote, Trade> copy(source, &second);
    EXPECT_EQ(copy.get_allocator().resource(), &second);
    EXPECT_EQ(contents(copy), contents(source));
    EXPECT_EQ(copy.block_capacity_limits<Trade>().max, 8u);

    const scoof::pmr::MultiHive<Quote, Trade> moved(std::move(source), &second); // unequal: element-wise
    EXPECT_EQ(contents(moved), sorted({"q1", "t2"}));
}

TEST(MultiHive, TypedRangeEraseMixesIteratorKinds) {
    Multi multi{Quote{1}, Quote{2}, Quote{3}, Trade{4}};
    auto& quotes = multi.hive<Quote>();
    const auto next = multi.erase(std::next(quotes.begin()), quotes.cend()); // iterator, const_iterator
    EXPECT_EQ(next, quotes.end());
    EXPECT_EQ(multi.size<Quote>(), 1u);
    EXPECT_EQ(multi.size<Trade>(), 1u);
}

TEST(MultiHive, IterationCrossesRunsOfEmptyTypes) {
    Wide multi;
    multi.emplace<Tag<1>>(1);
    multi.emplace<Tag<4>>(4); // 0, 2 and 3 stay empty
    std::vector<int> forward;
    for (auto it = multi.begin(); it != multi.end(); ++it) {
        forward.push_back((*it).visit([](const auto& tag) { return tag.value; }));
    }
    EXPECT_EQ(forward, (std::vector<int>{1, 4}));

    auto it = multi.end();
    --it;
    EXPECT_EQ((*it).get<Tag<4>>().value, 4);
    --it; // back across types 3 and 2
    EXPECT_EQ((*it).get<Tag<1>>().value, 1);
    EXPECT_EQ(it, multi.begin());

    const auto after = multi.erase(it); // forward across the empty run, to the next type
    EXPECT_EQ((*after).get<Tag<4>>().value, 4);
    const auto last = multi.erase(after);
    EXPECT_EQ(last, multi.end());
    EXPECT_TRUE(multi.empty());
    EXPECT_EQ(multi.begin(), multi.end());
}

TEST(MultiHive, RangeEraseHandsEachTypeItsPart) {
    Wide multi(HiveLimits(4, 8));
    for (int i = 0; i < 10; ++i) {
        multi.emplace<Tag<0>>(i);
        multi.emplace<Tag<2>>(100 + i);
        multi.emplace<Tag<3>>(200 + i);
    }
    const auto capacity = multi.capacity<Tag<2>>();

    // From the 6th element of type 0, past all of type 2 (covered whole), into type 3.
    const auto from = std::next(multi.cbegin(), 5);
    const auto to = std::next(multi.cbegin(), 23);
    const int at_to = (*to).get<Tag<3>>().value;
    const auto result = multi.erase(from, to);
    EXPECT_EQ((*result).get<Tag<3>>().value, at_to);
    EXPECT_EQ(multi.size<Tag<0>>(), 5u);
    EXPECT_EQ(multi.size<Tag<2>>(), 0u);
    EXPECT_EQ(multi.size<Tag<3>>(), 7u);
    EXPECT_EQ(multi.capacity<Tag<2>>(), capacity); // cleared, blocks kept for reuse

    // Empty ranges, at a type boundary and at the end.
    EXPECT_EQ(multi.erase(result, result), result);
    EXPECT_EQ(multi.erase(multi.cend(), multi.cend()), multi.end());

    // Up to the end, where the last type is empty: end() is the empty Hive's.
    const auto tail = multi.erase(std::next(multi.cbegin(), 2), multi.cend());
    EXPECT_EQ(tail, multi.end());
    EXPECT_EQ(values_of(multi).size(), 2u);
}

TEST(MultiHive, ConstructorsWithLimits) {
    const Multi listed({Quote{1}, Trade{2}}, HiveLimits(4, 16));
    EXPECT_EQ(listed.block_capacity_limits<Quote>().max, 16u);
    EXPECT_EQ(walk(listed), (std::vector<std::string>{"q1", "t2"}));

    const std::vector<std::variant<Quote, Trade, std::string>> mixed{Trade{3}, std::string("s")};
    const Multi ranged(std::from_range, mixed, HiveLimits(8, 8));
    EXPECT_EQ(ranged.block_capacity_limits<std::string>().min, 8u);
    EXPECT_EQ(ranged.capacity(), 16u); // one block of eight for each type in use
}

TEST(MultiHive, IterationNeverThrows) {
    static_assert(noexcept(++std::declval<Multi::iterator&>()));
    static_assert(noexcept(--std::declval<Multi::iterator&>()));
    static_assert(noexcept(*std::declval<const Multi::iterator&>()));
    static_assert(noexcept(std::declval<Multi&>().begin()));
    static_assert(noexcept(std::declval<const Multi&>().rend()));
}
