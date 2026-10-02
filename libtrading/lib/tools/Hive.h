#pragma once

#include <algorithm>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <memory_resource>
#include <numeric>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "tools/Config.h"

namespace scoof {
    /// Minimum and maximum element capacity of a Hive block, as std::hive_limits.
    struct HiveLimits {
        std::size_t min;
        std::size_t max;

        constexpr HiveLimits(const std::size_t minimum, const std::size_t maximum) noexcept:
            min(minimum),
            max(maximum) {}
    };

    namespace detail {
        template<typename R, typename T>
        concept container_compatible_range = std::ranges::input_range<R> && std::convertible_to<std::ranges::range_reference_t<R>, T>;
    }

    /**
     * Unordered container with stable element addresses and O(1) insertion and erasure, following
     * the interface of C++26 std::hive (P0447), so it can be swapped for it once the standard
     * library ships one.
     *
     * - Elements live in blocks and never move: pointers, references and iterators stay valid until
     *   their element is erased, or the hive is sorted, reshaped, shrunk, assigned to or cleared.
     * - Erased slots are reused by later insertions, so the insertion position is unspecified.
     * - Emptied blocks are kept as reserved capacity until trim_capacity() or shrink_to_fit().
     * - Iteration skips erased slots in O(1) per step. Each block keeps a skipfield following the
     *   low-complexity jump-counting pattern: every run of erased slots stores its length at both
     *   ends (all other entries are 0 for live slots, or stale), and the first slot of every run
     *   holds the links of the block's free list of runs.
     * - Allocators must use raw pointers.
     */
    template<typename T, typename Allocator = std::allocator<T>>
    class Hive final {
        using AllocTraits = std::allocator_traits<Allocator>;
        static_assert(std::same_as<typename AllocTraits::value_type, T>, "Hive allocator value_type must be T");
        static_assert(std::is_pointer_v<typename AllocTraits::pointer>, "Hive supports allocators with raw pointers only");

        /// Skipfield entry (the length of the erased run it starts or ends, else 0), and slot index.
        using Skip = std::uint16_t;
        static constexpr Skip NONE = std::numeric_limits<Skip>::max(); // no slot: block capacity stays below it

        /// Links of the block's free list of erased runs, kept in the first slot of each run.
        struct FreeLinks {
            Skip prev;
            Skip next;
        };

        union Slot {
            Slot() noexcept {}
            ~Slot() {}

            T value;
            FreeLinks links;
        };

        /// A block. The counters fit in a Skip (capacity < NONE), which packs it into one cache line.
        struct Group {
            Slot* slots{};
            Skip* skipfield{};       // capacity + 1 entries; the last one stays 0 to stop iteration
            Group* next{};           // iteration order
            Group* prev{};
            Group* next_erased{};    // groups with erased slots to reuse
            Group* prev_erased{};
            std::size_t number{};    // increases along the iteration order, so iterators can be ordered
            Skip capacity{};
            Skip high{};             // slots [0, high) have been used; the rest never held an element
            Skip size{};             // live elements
            Skip free_head{NONE};    // first slot of the first erased run to reuse
        };
        static_assert(sizeof(void*) != 8 || sizeof(Group) == 64);

        using SlotAllocator = AllocTraits::template rebind_alloc<Slot>;
        using SlotTraits = std::allocator_traits<SlotAllocator>;
        using GroupAllocator = AllocTraits::template rebind_alloc<Group>;
        using GroupTraits = std::allocator_traits<GroupAllocator>;

        static constexpr HiveLimits HARD_LIMITS{2, NONE}; // slot indices must stay below NONE
        static constexpr HiveLimits DEFAULT_LIMITS{8, 8192};

        template<bool Const>
        class Iterator final {
        public:
            using iterator_concept = std::bidirectional_iterator_tag;
            using iterator_category = std::bidirectional_iterator_tag;
            using value_type = T;
            using difference_type = std::ptrdiff_t;
            using pointer = std::conditional_t<Const, const T*, T*>;
            using reference = std::conditional_t<Const, const T&, T&>;

            Iterator() noexcept = default;

            /// iterator converts to const_iterator. A template, so it never counts as a copy constructor.
            template<bool OtherConst> requires (Const && !OtherConst)
            Iterator(const Iterator<OtherConst>& other) noexcept:
                _group(other._group),
                _index(other._index) {}

            [[nodiscard]]
            reference operator*() const noexcept {
                return _group->slots[_index].value;
            }

            [[nodiscard]]
            pointer operator->() const noexcept {
                return std::addressof(_group->slots[_index].value);
            }

            Iterator& operator++() noexcept {
                std::size_t index = _index + 1;
                // A block without erasures needs no skipfield. Testing that (it only changes from block
                // to block, so it is predicted) keeps the skipfield load off the critical path of a
                // dense walk; a block with erasures adds the skip unconditionally, as a mispredicted
                // branch per erased run would cost more.
                if (_group->size != _group->high) {
                    index += _group->skipfield[index]; // the next slot is live, or starts an erased run
                }
                if (index == _group->high && _group->next != nullptr) {
                    _group = _group->next;
                    index = _group->skipfield[0];
                }
                _index = index;
                return *this;
            }

            Iterator operator++(int) noexcept {
                Iterator copy = *this;
                ++*this;
                return copy;
            }

            Iterator& operator--() noexcept {
                if (_index != 0) {
                    const std::size_t last = _index - 1;
                    const std::size_t skip = _group->skipfield[last]; // live, or ends an erased run
                    if (skip <= last) {
                        _index = last - skip;
                        return *this;
                    }
                }
                _group = _group->prev; // a block never ends with all its slots erased
                const std::size_t last = _group->high - 1;
                _index = last - _group->skipfield[last];
                return *this;
            }

            Iterator operator--(int) noexcept {
                Iterator copy = *this;
                --*this;
                return copy;
            }

            friend bool operator==(const Iterator& a, const Iterator& b) noexcept {
                return a._group == b._group && a._index == b._index;
            }

            friend std::strong_ordering operator<=>(const Iterator& a, const Iterator& b) noexcept {
                if (a._group == b._group) {
                    return a._index <=> b._index;
                }
                return a._group->number <=> b._group->number;
            }

        private:
            friend Hive;
            friend class Iterator<!Const>;

            Iterator(Group* group, const std::size_t index) noexcept:
                _group(group),
                _index(index) {}

            Group* _group{};
            std::size_t _index{};
        };

    public:
        using value_type = T;
        using allocator_type = Allocator;
        using pointer = AllocTraits::pointer;
        using const_pointer = AllocTraits::const_pointer;
        using reference = value_type&;
        using const_reference = const value_type&;
        using size_type = std::size_t;
        using difference_type = std::ptrdiff_t;
        using iterator = Iterator<false>;
        using const_iterator = Iterator<true>;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        // ---- Construction -------------------------------------------------------------------

        Hive() noexcept(noexcept(Allocator())):
            Hive(Allocator()) {}

        explicit Hive(const Allocator& alloc) noexcept:
            _alloc(alloc) {}

        explicit Hive(const HiveLimits limits):
            Hive(limits, Allocator()) {}

        Hive(const HiveLimits limits, const Allocator& alloc):
            _alloc(alloc),
            _limits(checked(limits)) {}

        explicit Hive(const size_type n, const Allocator& alloc = Allocator()):
            Hive(alloc) {
            insert_default(n);
        }

        Hive(const size_type n, const HiveLimits limits, const Allocator& alloc = Allocator()):
            Hive(limits, alloc) {
            insert_default(n);
        }

        Hive(const size_type n, const T& value, const Allocator& alloc = Allocator()):
            Hive(alloc) {
            insert(n, value);
        }

        Hive(const size_type n, const T& value, const HiveLimits limits, const Allocator& alloc = Allocator()):
            Hive(limits, alloc) {
            insert(n, value);
        }

        template<std::input_iterator It>
        Hive(It first, It last, const Allocator& alloc = Allocator()):
            Hive(alloc) {
            insert(std::move(first), std::move(last));
        }

        template<std::input_iterator It>
        Hive(It first, It last, const HiveLimits limits, const Allocator& alloc = Allocator()):
            Hive(limits, alloc) {
            insert(std::move(first), std::move(last));
        }

        template<detail::container_compatible_range<T> R>
        Hive(std::from_range_t, R&& range, const Allocator& alloc = Allocator()):
            Hive(alloc) {
            insert_range(std::forward<R>(range));
        }

        template<detail::container_compatible_range<T> R>
        Hive(std::from_range_t, R&& range, const HiveLimits limits, const Allocator& alloc = Allocator()):
            Hive(limits, alloc) {
            insert_range(std::forward<R>(range));
        }

        Hive(const std::initializer_list<T> values, const Allocator& alloc = Allocator()):
            Hive(alloc) {
            insert_range(values);
        }

        Hive(const std::initializer_list<T> values, const HiveLimits limits, const Allocator& alloc = Allocator()):
            Hive(limits, alloc) {
            insert_range(values);
        }

        Hive(const Hive& other):
            Hive(other, AllocTraits::select_on_container_copy_construction(other._alloc)) {}

        Hive(const Hive& other, const std::type_identity_t<Allocator>& alloc):
            Hive(other._limits, alloc) {
            copy_elements(other);
        }

        Hive(Hive&& other) noexcept:
            _alloc(std::move(other._alloc)) {
            take_blocks(other);
        }

        Hive(Hive&& other, const std::type_identity_t<Allocator>& alloc):
            Hive(other._limits, alloc) {
            if (_alloc == other._alloc) {
                take_blocks(other);
            } else {
                move_elements(other);
            }
        }

        ~Hive() {
            release();
        }

        /// Copies the elements; the block capacity limits stay those of *this.
        Hive& operator=(const Hive& other) {
            if (this != std::addressof(other)) {
                if constexpr (AllocTraits::propagate_on_container_copy_assignment::value) {
                    if (_alloc != other._alloc) {
                        release(); // the memory belongs to the allocator being replaced
                    }
                    _alloc = other._alloc;
                }
                clear();
                copy_elements(other);
            }
            return *this;
        }

        /// Takes over the blocks (and their limits) if the allocators allow, else moves the elements.
        Hive& operator=(Hive&& other) noexcept(
            AllocTraits::propagate_on_container_move_assignment::value || AllocTraits::is_always_equal::value) {
            if (this == std::addressof(other)) {
                return *this;
            }

            if constexpr (AllocTraits::propagate_on_container_move_assignment::value) {
                release();
                _alloc = std::move(other._alloc);
                take_blocks(other);
            } else if (_alloc == other._alloc) {
                release();
                take_blocks(other);
            } else {
                clear();
                move_elements(other);
            }
            return *this;
        }

        Hive& operator=(const std::initializer_list<T> values) {
            assign_range(values);
            return *this;
        }

        template<std::input_iterator It>
        void assign(It first, It last) {
            clear();
            insert(std::move(first), std::move(last));
        }

        template<detail::container_compatible_range<T> R>
        void assign_range(R&& range) {
            clear();
            insert_range(std::forward<R>(range));
        }

        void assign(const size_type n, const T& value) {
            clear();
            insert(n, value);
        }

        void assign(const std::initializer_list<T> values) {
            assign_range(values);
        }

        [[nodiscard]]
        allocator_type get_allocator() const noexcept {
            return _alloc;
        }

        // ---- Iterators ----------------------------------------------------------------------

        [[nodiscard]]
        iterator begin() noexcept {
            return _front != nullptr ? iterator(_front, _front->skipfield[0]) : end();
        }

        [[nodiscard]]
        const_iterator begin() const noexcept {
            return _front != nullptr ? const_iterator(_front, _front->skipfield[0]) : end();
        }

        [[nodiscard]]
        iterator end() noexcept {
            return _back != nullptr ? iterator(_back, _back->high) : iterator();
        }

        [[nodiscard]]
        const_iterator end() const noexcept {
            return _back != nullptr ? const_iterator(_back, _back->high) : const_iterator();
        }

        [[nodiscard]]
        reverse_iterator rbegin() noexcept {
            return reverse_iterator(end());
        }

        [[nodiscard]]
        const_reverse_iterator rbegin() const noexcept {
            return const_reverse_iterator(end());
        }

        [[nodiscard]]
        reverse_iterator rend() noexcept {
            return reverse_iterator(begin());
        }

        [[nodiscard]]
        const_reverse_iterator rend() const noexcept {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]]
        const_iterator cbegin() const noexcept {
            return begin();
        }

        [[nodiscard]]
        const_iterator cend() const noexcept {
            return end();
        }

        [[nodiscard]]
        const_reverse_iterator crbegin() const noexcept {
            return rbegin();
        }

        [[nodiscard]]
        const_reverse_iterator crend() const noexcept {
            return rend();
        }

        /// Calls f(element) for every element, in iteration order. Not in std::hive: one loop per
        /// block, a plain one over the slots of a block without erasures, so it beats the iterators.
        template<typename F>
        void for_each(F&& f) {
            for_each_in(*this, f);
        }

        template<typename F>
        void for_each(F&& f) const {
            for_each_in(*this, f);
        }

        // ---- Capacity -----------------------------------------------------------------------

        [[nodiscard]]
        bool empty() const noexcept {
            return _size == 0;
        }

        [[nodiscard]]
        size_type size() const noexcept {
            return _size;
        }

        [[nodiscard]]
        size_type max_size() const noexcept {
            return std::min<size_type>(SlotTraits::max_size(SlotAllocator(_alloc)), std::numeric_limits<difference_type>::max());
        }

        /// Element slots of all blocks, the reserved empty ones included.
        [[nodiscard]]
        size_type capacity() const noexcept {
            return _capacity;
        }

        /// Reserves empty blocks until capacity() is at least `n`.
        void reserve(const size_type n) {
            add_blocks(n, 0);
        }

        /**
         * Moves the elements into fresh, tightly sized blocks if that saves at least a minimum block
         * (fresh blocks waste less than that), freeing all old ones; else just frees the reserved
         * blocks. Has no effect if it throws.
         */
        void shrink_to_fit() {
            size_type reserved = 0;
            for (const Group* group = _unused; group != nullptr; group = group->next) {
                reserved += group->capacity;
            }

            if (_capacity - reserved - _size >= _limits.min) {
                reallocate(_limits);
            } else {
                trim_capacity();
            }
        }

        void trim_capacity() noexcept {
            trim_capacity(0);
        }

        /// Frees reserved empty blocks as long as capacity() stays at least `n`.
        void trim_capacity(const size_type n) noexcept {
            Group** link = &_unused;
            while (*link != nullptr && _capacity > n) {
                Group* group = *link;
                if (_capacity - group->capacity >= n) {
                    *link = group->next;
                    destroy_group(group);
                } else {
                    link = &group->next;
                }
            }
        }

        [[nodiscard]]
        HiveLimits block_capacity_limits() const noexcept {
            return _limits;
        }

        [[nodiscard]]
        static constexpr HiveLimits block_capacity_default_limits() noexcept {
            return DEFAULT_LIMITS;
        }

        [[nodiscard]]
        static constexpr HiveLimits block_capacity_hard_limits() noexcept {
            return HARD_LIMITS;
        }

        /// Changes the block capacity limits, moving the elements if a block falls outside them.
        /// Has no effect if it throws.
        void reshape(const HiveLimits limits) {
            const HiveLimits valid = checked(limits);
            for (const Group* group = _front; group != nullptr; group = group->next) {
                if (!fits(group->capacity, valid)) {
                    reallocate(valid); // takes the new limits and frees every old block
                    return;
                }
            }

            _limits = valid;
            Group** link = &_unused;
            while (*link != nullptr) {
                Group* group = *link;
                if (fits(group->capacity, valid)) {
                    link = &group->next;
                } else {
                    *link = group->next;
                    destroy_group(group);
                }
            }
        }

        // ---- Modifiers ----------------------------------------------------------------------

        /// Reuses an erased slot if there is one, else appends. O(1) amortized.
        template<typename... Args>
        iterator emplace(Args&&... args) {
            if (_erased != nullptr) {
                return emplace_erased(std::forward<Args>(args)...);
            }

            if (_back != nullptr && _back->high < _back->capacity) {
                Group* group = _back;
                construct(group->slots[group->high], std::forward<Args>(args)...);
                ++group->size;
                ++_size;
                return iterator(group, group->high++);
            }

            Group* group = take_group();
            try {
                construct(group->slots[0], std::forward<Args>(args)...);
            } catch (...) {
                park(group);
                throw;
            }
            link_back(group);
            group->high = group->size = 1;
            ++_size;
            return iterator(group, 0);
        }

        /// The hint is ignored: the position of a new element is up to the hive.
        template<typename... Args>
        iterator emplace_hint(const_iterator, Args&&... args) {
            return emplace(std::forward<Args>(args)...);
        }

        iterator insert(const T& value) {
            return emplace(value);
        }

        iterator insert(T&& value) {
            return emplace(std::move(value));
        }

        iterator insert(const_iterator, const T& value) {
            return emplace(value);
        }

        iterator insert(const_iterator, T&& value) {
            return emplace(std::move(value));
        }

        void insert(const std::initializer_list<T> values) {
            insert_range(values);
        }

        template<detail::container_compatible_range<T> R>
        void insert_range(R&& range) {
            if constexpr (std::ranges::forward_range<R> || std::ranges::sized_range<R>) {
                grow_by(static_cast<size_type>(std::ranges::distance(range)));
            }
            for (auto&& value: range) {
                emplace(std::forward<decltype(value)>(value));
            }
        }

        template<std::input_iterator It>
        void insert(It first, const It last) {
            if constexpr (std::forward_iterator<It>) {
                grow_by(static_cast<size_type>(std::distance(first, last)));
            }
            for (; first != last; ++first) {
                emplace(*first);
            }
        }

        void insert(const size_type n, const T& value) {
            grow_by(n);
            for (size_type i = 0; i < n; ++i) {
                emplace(value);
            }
        }

        /// O(1). Returns the iterator following the erased element.
        iterator erase(const const_iterator position) {
            Group* group = position._group;
            const size_type index = position._index;
            destroy(group->slots[index]);
            --_size;
            if (--group->size == 0) {
                Group* next = group->next;
                retire_group(group);
                return next != nullptr ? iterator(next, next->skipfield[0]) : end();
            }

            Skip* skipfield = group->skipfield;
            const size_type before = index == 0 ? 0 : skipfield[index - 1]; // run ending just before
            const size_type after = skipfield[index + 1];                    // run starting just after
            if (before == 0 && after == 0) {
                skipfield[index] = 1;
                push_free_run(group, index);
            } else if (after == 0) {
                skipfield[index] = skipfield[index - before] = static_cast<Skip>(before + 1);
            } else if (before == 0) {
                skipfield[index] = skipfield[index + after] = static_cast<Skip>(after + 1);
                move_free_run(group, index + 1, index);
            } else {
                skipfield[index - before] = skipfield[index + after] = static_cast<Skip>(before + after + 1);
                unlink_free_run(group, index + 1);
            }

            const size_type next = index + 1 + after;
            if (next == group->high && group->next != nullptr) {
                return iterator(group->next, group->next->skipfield[0]);
            }
            return iterator(group, next);
        }

        iterator erase(const_iterator first, const const_iterator last) {
            if (first == cbegin() && last == cend()) {
                clear(); // same result, without updating the skipfields element by element
                return end();
            }

            if (last == cend()) {
                while (first != cend()) { // end() moves if the last block empties
                    first = erase(first);
                }
                return end();
            }

            while (first != last) {
                first = erase(first);
            }
            return iterator(last._group, last._index);
        }

        void swap(Hive& other) noexcept(
            AllocTraits::propagate_on_container_swap::value || AllocTraits::is_always_equal::value) {
            if constexpr (AllocTraits::propagate_on_container_swap::value) {
                using std::swap;
                swap(_alloc, other._alloc);
            }
            std::swap(_front, other._front);
            std::swap(_back, other._back);
            std::swap(_erased, other._erased);
            std::swap(_unused, other._unused);
            std::swap(_size, other._size);
            std::swap(_capacity, other._capacity);
            std::swap(_limits, other._limits);
        }

        /// Destroys the elements and keeps their blocks for reuse.
        void clear() noexcept {
            for (Group* group = _front; group != nullptr;) {
                Group* next = group->next;
                destroy_elements(group);
                recycle(group);
                group = next;
            }
            _front = _back = _erased = nullptr;
            _size = 0;
        }

        // ---- Operations ---------------------------------------------------------------------

        /**
         * Moves the blocks of `other` into *this, without copying or moving any element: pointers,
         * references and iterators to them now refer into *this. The allocators must compare equal.
         * Throws length_error, changing nothing, if a block of `other` is outside this hive's limits.
         */
        void splice(Hive& other) {
            if (this == std::addressof(other) || other._front == nullptr) {
                return;
            }

            size_type moved = 0;
            for (const Group* group = other._front; group != nullptr; group = group->next) {
                if (!fits(group->capacity, _limits)) {
                    throw std::length_error("Hive::splice block capacity is outside the destination limits");
                }
                moved += group->capacity;
            }

            std::size_t number = _back != nullptr ? _back->number + 1 : 0;
            for (Group* group = other._front; group != nullptr; group = group->next) {
                group->number = number++;
            }
            if (_back != nullptr) {
                _back->next = other._front;
                other._front->prev = _back;
            } else {
                _front = other._front;
            }
            _back = other._back;

            if (other._erased != nullptr) {
                Group* tail = other._erased;
                while (tail->next_erased != nullptr) {
                    tail = tail->next_erased;
                }
                tail->next_erased = _erased;
                if (_erased != nullptr) {
                    _erased->prev_erased = tail;
                }
                _erased = other._erased;
            }

            _size += other._size;
            _capacity += moved;
            other._capacity -= moved;
            other._front = other._back = other._erased = nullptr;
            other._size = 0;
        }

        void splice(Hive&& other) {
            splice(other);
        }

        /// Erases every element equal (by `pred`) to the one before it. Returns the number erased.
        template<typename BinaryPredicate = std::equal_to<T>>
        size_type unique(BinaryPredicate pred = BinaryPredicate()) {
            if (_size < 2) {
                return 0;
            }

            size_type removed = 0;
            iterator previous = begin();
            for (iterator current = std::next(previous); current != end();) {
                if (pred(*previous, *current)) {
                    current = erase(current);
                    ++removed;
                } else {
                    previous = current++;
                }
            }
            return removed;
        }

        /**
         * Sorts by moving the values between the existing slots; no slot is added or freed. The
         * positions are sorted first, then each value moves straight to its place, one permutation
         * cycle at a time: n moves plus one per cycle, through a single temporary. Nothing is moved
         * if `comp` throws.
         */
        template<typename Compare = std::less<T>>
        void sort(Compare comp = Compare()) {
            if (_size < 2) {
                return;
            }

            std::vector<T*, typename AllocTraits::template rebind_alloc<T*>> slots(_alloc);
            slots.reserve(_size);
            for (T& value: *this) {
                slots.push_back(std::addressof(value));
            }
            // source[k]: the position whose value belongs at position k.
            std::vector<size_type, typename AllocTraits::template rebind_alloc<size_type>> source(_size, _alloc);
            std::iota(source.begin(), source.end(), size_type{0});
            std::sort(source.begin(), source.end(), [&](const size_type a, const size_type b) {
                return comp(*slots[a], *slots[b]);
            });

            for (size_type start = 0; start < _size; ++start) {
                if (source[start] == start) {
                    continue;
                }

                T value = std::move(*slots[start]);
                size_type at = start;
                while (source[at] != start) {
                    const size_type from = source[at];
                    *slots[at] = std::move(*slots[from]);
                    source[at] = at;
                    at = from;
                }
                *slots[at] = std::move(value);
                source[at] = at;
            }
        }

        /// Iterator to the element `element` points to, found in O(number of blocks).
        [[nodiscard]]
        iterator get_iterator(const const_pointer element) noexcept {
            // T is the first member of the Slot union, so the two are pointer-interconvertible.
            const auto* slot = reinterpret_cast<const Slot*>(element);
            constexpr std::less<const Slot*> less;
            for (Group* group = _front; group != nullptr; group = group->next) {
                if (!less(slot, group->slots) && less(slot, group->slots + group->high)) {
                    return iterator(group, static_cast<size_type>(slot - group->slots));
                }
            }
            return end();
        }

        [[nodiscard]]
        const_iterator get_iterator(const const_pointer element) const noexcept {
            return const_cast<Hive*>(this)->get_iterator(element);
        }

    private:
        [[nodiscard]]
        static HiveLimits checked(const HiveLimits limits) {
            if (limits.min > limits.max || limits.min < HARD_LIMITS.min || limits.max > HARD_LIMITS.max) {
                throw std::length_error("Hive block capacity limits are invalid or outside the hard limits");
            }
            return limits;
        }

        [[nodiscard]]
        static bool fits(const size_type capacity, const HiveLimits limits) noexcept {
            return capacity >= limits.min && capacity <= limits.max;
        }

        template<typename... Args>
        void construct(Slot& slot, Args&&... args) {
            AllocTraits::construct(_alloc, std::addressof(slot.value), std::forward<Args>(args)...);
        }

        void destroy(Slot& slot) noexcept {
            AllocTraits::destroy(_alloc, std::addressof(slot.value));
        }

        /// Adds reserved blocks until capacity() is at least `n`, each at least `min_block` large
        /// (within the limits) or else just as large as the shortfall.
        void add_blocks(const size_type n, const size_type min_block) {
            if (n <= _capacity) {
                return;
            }
            if (n > max_size()) {
                throw std::length_error("Hive capacity would exceed max_size()");
            }

            while (_capacity < n) {
                park(create_group(std::clamp(std::max(n - _capacity, min_block), _limits.min, _limits.max)));
            }
        }

        /// Reserves room for `count` more elements ahead of a bulk insertion. Unlike reserve(), the
        /// blocks are at least as large as the hive, so it keeps growing geometrically.
        void grow_by(const size_type count) {
            if (count > max_size() - _size) {
                throw std::length_error("Hive insertion would exceed max_size()");
            }
            add_blocks(_size + count, _size);
        }

        void insert_default(const size_type n) {
            grow_by(n);
            for (size_type i = 0; i < n; ++i) {
                emplace();
            }
        }

        /// Size known up front, so the source is walked once (std::distance on hive iterators is O(n)).
        void copy_elements(const Hive& other) {
            grow_by(other._size);
            for (const T& value: other) {
                emplace(value);
            }
        }

        void move_elements(Hive& other) {
            grow_by(other._size);
            for (T& value: other) {
                emplace(std::move(value));
            }
            other.clear();
        }

        /// Constructs the element in the first slot of the first erased run of the first such group.
        template<typename... Args>
        iterator emplace_erased(Args&&... args) {
            Group* group = _erased;
            const size_type index = group->free_head;
            const size_type run = group->skipfield[index];
            const FreeLinks links = group->slots[index].links;
            try {
                construct(group->slots[index], std::forward<Args>(args)...);
            } catch (...) {
                group->slots[index].links = links; // a throwing constructor may have scribbled over them
                throw;
            }

            Skip* skipfield = group->skipfield;
            skipfield[index] = 0;
            if (run == 1) {
                group->free_head = links.next;
                if (links.next == NONE) {
                    unlink_erased(group);
                } else {
                    group->slots[links.next].links.prev = NONE;
                }
            } else {
                const auto start = static_cast<Skip>(index + 1);
                skipfield[start] = skipfield[index + run - 1] = static_cast<Skip>(run - 1);
                group->slots[start].links = FreeLinks{NONE, links.next};
                if (links.next != NONE) {
                    group->slots[links.next].links.prev = start;
                }
                group->free_head = start;
            }
            ++group->size;
            ++_size;
            return iterator(group, index);
        }

        void push_free_run(Group* group, const size_type start) noexcept {
            group->slots[start].links = FreeLinks{NONE, group->free_head};
            if (group->free_head == NONE) {
                link_erased(group);
            } else {
                group->slots[group->free_head].links.prev = static_cast<Skip>(start);
            }
            group->free_head = static_cast<Skip>(start);
        }

        /// The free-list link that follows run `prev`: the list head if `prev` is NONE.
        [[nodiscard]]
        static Skip& next_link(Group* group, const Skip prev) noexcept {
            return prev != NONE ? group->slots[prev].links.next : group->free_head;
        }

        /// The erased run listed at `from` now starts at `to`.
        void move_free_run(Group* group, const size_type from, const size_type to) noexcept {
            const FreeLinks links = group->slots[from].links;
            group->slots[to].links = links;
            next_link(group, links.prev) = static_cast<Skip>(to);
            if (links.next != NONE) {
                group->slots[links.next].links.prev = static_cast<Skip>(to);
            }
        }

        /// Only used when the run merges into an earlier one, so the free list never becomes empty.
        void unlink_free_run(Group* group, const size_type start) noexcept {
            const FreeLinks links = group->slots[start].links;
            next_link(group, links.prev) = links.next;
            if (links.next != NONE) {
                group->slots[links.next].links.prev = links.prev;
            }
        }

        void link_erased(Group* group) noexcept {
            group->prev_erased = nullptr;
            group->next_erased = _erased;
            if (_erased != nullptr) {
                _erased->prev_erased = group;
            }
            _erased = group;
        }

        void unlink_erased(Group* group) noexcept {
            (group->prev_erased != nullptr ? group->prev_erased->next_erased : _erased) = group->next_erased;
            if (group->next_erased != nullptr) {
                group->next_erased->prev_erased = group->prev_erased;
            }
            group->next_erased = group->prev_erased = nullptr;
        }

        void link_back(Group* group) noexcept {
            group->prev = _back;
            group->next = nullptr;
            group->number = _back != nullptr ? _back->number + 1 : 0;
            (_back != nullptr ? _back->next : _front) = group;
            _back = group;
        }

        /// Unlinks an emptied group and keeps it for reuse.
        void retire_group(Group* group) noexcept {
            (group->prev != nullptr ? group->prev->next : _front) = group->next;
            (group->next != nullptr ? group->next->prev : _back) = group->prev;
            if (group->free_head != NONE) {
                unlink_erased(group);
            }
            recycle(group);
        }

        /// A reserved empty group if there is one (link_back() relinks it), else a new one sized to
        /// grow the hive geometrically.
        [[nodiscard]]
        Group* take_group() {
            if (_unused != nullptr) {
                return std::exchange(_unused, _unused->next);
            }
            return create_group(std::clamp(_size, _limits.min, _limits.max));
        }

        /// Keeps an empty, reset group for reuse.
        void park(Group* group) noexcept {
            group->next = _unused;
            _unused = group;
        }

        /// Resets a group whose elements are gone, and parks it.
        void recycle(Group* group) noexcept {
            std::fill_n(group->skipfield, group->high, Skip{0}); // everything from `high` on is 0 already
            group->prev = group->next_erased = group->prev_erased = nullptr;
            group->high = group->size = 0;
            group->free_head = NONE;
            park(group);
        }

        void destroy_elements(Group* group) noexcept {
            if constexpr (!std::is_trivially_destructible_v<T>) {
                for (size_type i = group->skipfield[0]; i < group->high; i += 1 + group->skipfield[i + 1]) {
                    destroy(group->slots[i]);
                }
            }
        }

        /// The skipfield is stored right after the slots, in the same allocation.
        [[nodiscard]]
        static constexpr size_type storage_slots(const size_type capacity) noexcept {
            return capacity + ((capacity + 1) * sizeof(Skip) + sizeof(Slot) - 1) / sizeof(Slot);
        }

        [[nodiscard]]
        Group* create_group(const size_type capacity) {
            SlotAllocator slot_alloc(_alloc);
            Slot* slots = SlotTraits::allocate(slot_alloc, storage_slots(capacity));
            GroupAllocator group_alloc(_alloc);
            Group* group = nullptr;
            try {
                group = GroupTraits::allocate(group_alloc, 1);
            } catch (...) {
                SlotTraits::deallocate(slot_alloc, slots, storage_slots(capacity));
                throw;
            }

            std::construct_at(group);
            group->slots = slots;
            group->skipfield = reinterpret_cast<Skip*>(slots + capacity);
            std::uninitialized_fill_n(group->skipfield, capacity + 1, Skip{0});
            group->capacity = static_cast<Skip>(capacity); // the limits keep it below NONE
            _capacity += capacity;
            return group;
        }

        void destroy_group(Group* group) noexcept {
            SlotAllocator slot_alloc(_alloc);
            SlotTraits::deallocate(slot_alloc, group->slots, storage_slots(group->capacity));
            _capacity -= group->capacity;
            GroupAllocator group_alloc(_alloc);
            std::destroy_at(group);
            GroupTraits::deallocate(group_alloc, group, 1);
        }

        /// Destroys every element and frees every block.
        void release() noexcept {
            for (Group* group = _front; group != nullptr;) {
                Group* next = group->next;
                destroy_elements(group);
                destroy_group(group);
                group = next;
            }
            for (Group* group = _unused; group != nullptr;) {
                Group* next = group->next;
                destroy_group(group);
                group = next;
            }
            _front = _back = _erased = _unused = nullptr;
            _size = 0;
        }

        /// Takes the blocks of `other`, whose allocator compares equal, and its limits, which they fit.
        void take_blocks(Hive& other) noexcept {
            _limits = other._limits;
            _front = std::exchange(other._front, nullptr);
            _back = std::exchange(other._back, nullptr);
            _erased = std::exchange(other._erased, nullptr);
            _unused = std::exchange(other._unused, nullptr);
            _size = std::exchange(other._size, 0);
            _capacity = std::exchange(other._capacity, 0);
        }

        /**
         * Moves the elements into fresh blocks sized for them within `limits`, which become the hive's,
         * and frees all old blocks. Has no effect if it throws, unless a T that cannot be copied threw
         * while moving (move_if_noexcept moves only what cannot throw, or cannot be copied).
         */
        void reallocate(const HiveLimits limits) {
            Hive fresh(limits, _alloc);
            fresh.reserve(_size);
            for (T& value: *this) {
                fresh.emplace(std::move_if_noexcept(value));
            }
            swap(fresh);
        }

        template<typename Self, typename F>
        static void for_each_in(Self& self, F& f) {
            using Element = std::conditional_t<std::is_const_v<Self>, const T&, T&>;
            for (Group* group = self._front; group != nullptr; group = group->next) {
                Slot* const slots = group->slots;
                const std::size_t high = group->high;
                if (group->size == high) {
                    for (std::size_t index = 0; index < high; ++index) {
                        std::invoke(f, static_cast<Element>(slots[index].value));
                    }
                    continue;
                }
                const Skip* const skipfield = group->skipfield;
                for (std::size_t index = skipfield[0]; index < high;) {
                    std::invoke(f, static_cast<Element>(slots[index].value));
                    ++index;
                    index += skipfield[index]; // the next slot is live, or starts an erased run
                }
            }
        }

        SCOOF_NO_UNIQUE_ADDRESS Allocator _alloc; // no space when stateless, like std::allocator
        Group* _front{};   // first block in iteration order
        Group* _back{};    // last block, the one appended to
        Group* _erased{};  // blocks with erased slots to reuse
        Group* _unused{};  // reserved empty blocks
        size_type _size{};
        size_type _capacity{};
        HiveLimits _limits{DEFAULT_LIMITS};
    };

    template<std::input_iterator It, typename Allocator = std::allocator<std::iter_value_t<It>>>
    Hive(It, It, Allocator = Allocator()) -> Hive<std::iter_value_t<It>, Allocator>;

    template<std::input_iterator It, typename Allocator = std::allocator<std::iter_value_t<It>>>
    Hive(It, It, HiveLimits, Allocator = Allocator()) -> Hive<std::iter_value_t<It>, Allocator>;

    template<std::ranges::input_range R, typename Allocator = std::allocator<std::ranges::range_value_t<R>>>
    Hive(std::from_range_t, R&&, Allocator = Allocator()) -> Hive<std::ranges::range_value_t<R>, Allocator>;

    template<std::ranges::input_range R, typename Allocator = std::allocator<std::ranges::range_value_t<R>>>
    Hive(std::from_range_t, R&&, HiveLimits, Allocator = Allocator()) -> Hive<std::ranges::range_value_t<R>, Allocator>;

    template<typename T, typename Allocator>
    void swap(Hive<T, Allocator>& a, Hive<T, Allocator>& b) noexcept(noexcept(a.swap(b))) {
        a.swap(b);
    }

    template<typename T, typename Allocator, typename Predicate>
    typename Hive<T, Allocator>::size_type erase_if(Hive<T, Allocator>& hive, Predicate pred) {
        typename Hive<T, Allocator>::size_type removed = 0;
        for (auto it = hive.begin(); it != hive.end();) {
            if (pred(*it)) {
                it = hive.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        return removed;
    }

    template<typename T, typename Allocator, typename U = T>
    typename Hive<T, Allocator>::size_type erase(Hive<T, Allocator>& hive, const U& value) {
        return erase_if(hive, [&](const T& element) { return element == value; });
    }

    namespace pmr {
        template<typename T>
        using Hive = scoof::Hive<T, std::pmr::polymorphic_allocator<T>>;
    }
}
