#pragma once

#include <algorithm>
#include <compare>
#include <concepts>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

#include "tools/TypePack.h"
#include "tools/hive/Hive.h"

namespace scoof {
    /**
     * Stores objects of several types Ts, each type in a Hive of its own, behind an interface like
     * Hive's: every element keeps a stable address, and a pass over one type stays a tight loop
     * over one memory layout.
     *
     * - Typed operations take or return the element's own Hive iterators: emplace<T>(), insert(T),
     *   erase(Hive<T>::iterator), get_iterator(const T*). hive<T>() gives the whole Hive<T> API.
     * - Whole-container operations (size, clear, reshape, splice, ...) apply to every type.
     * - Whole-container iteration goes type by type, in the order of Ts, and in Hive order within a
     *   type. Its iterators dereference to a Ref, a handle to an element of any of the types read
     *   with visit(), is<T>(), get<T>() or get_if<T>(). for_each() is the same pass, minus the Ref.
     * - Iterators, pointers and references are invalidated as by the Hive of the element's type;
     *   the end iterator also follows the Hive of the last type.
     */
    template<typename Allocator, typename... Ts>
    class BasicMultiHive final {
        static_assert(sizeof...(Ts) > 0, "MultiHive needs at least one type");
        static_assert(distinct_types<Ts...>(), "MultiHive types must be distinct");
        static_assert(((std::is_object_v<Ts> && !std::is_const_v<Ts> && !std::is_volatile_v<Ts>) && ...),
            "MultiHive types must be cv-unqualified object types");

        static constexpr std::size_t COUNT = sizeof...(Ts);

        template<typename T>
        using AllocatorFor = std::allocator_traits<Allocator>::template rebind_alloc<T>;

        template<std::size_t I>
        using TypeAt = std::tuple_element_t<I, std::tuple<Ts...>>;

    public:
        template<typename T>
        using hive_type = Hive<T, AllocatorFor<T>>;

    private:
        /// Index of the type whose Hive iterator (or const_iterator) It is, or COUNT.
        template<typename It>
        static constexpr std::size_t ITERATOR_INDEX = std::min(
            index_of<It, typename hive_type<Ts>::iterator...>(),
            index_of<It, typename hive_type<Ts>::const_iterator...>());

        template<typename It>
        static constexpr bool IS_HIVE_ITERATOR = ITERATOR_INDEX<It> < COUNT;

        /// Calls f(std::integral_constant<std::size_t, I>) for the runtime index i == I.
        template<typename F>
        static void with_index(const std::size_t i, F&& f) {
            [&]<std::size_t... I>(std::index_sequence<I...>) {
                // Every index is looked at, though only one is `i`: there are as few as types.
                ([&] {
                    if (i == I) {
                        f(std::integral_constant<std::size_t, I>{});
                    }
                }(), ...);
            }(std::index_sequence_for<Ts...>{});
        }

    public:
        /// Handle to one element of any of the types; cheap to copy, valid as long as the element.
        template<bool Const>
        class Ref final {
            template<typename T>
            using Pointer = std::conditional_t<Const, const T*, T*>;

            template<typename T>
            using Reference = std::conditional_t<Const, const T&, T&>;

        public:
            template<typename T> requires one_of<std::remove_const_t<T>, Ts...> && (Const || !std::is_const_v<T>)
            explicit Ref(T& element) noexcept:
                _pointer(std::in_place_index<index_of<std::remove_const_t<T>, Ts...>()>, std::addressof(element)) {}

            /// Ref converts to const Ref.
            template<bool OtherConst> requires (Const && !OtherConst)
            Ref(const Ref<OtherConst>& other) noexcept:
                _pointer(std::visit([](auto* element) { return Ref(*element)._pointer; }, other._pointer)) {}

            /// Position of the element's type in Ts.
            [[nodiscard]]
            std::size_t index() const noexcept {
                return _pointer.index();
            }

            template<typename T> requires one_of<T, Ts...>
            [[nodiscard]]
            bool is() const noexcept {
                return std::holds_alternative<Pointer<T>>(_pointer);
            }

            /// The element as a T; throws std::bad_variant_access if it is of another type.
            template<typename T> requires one_of<T, Ts...>
            [[nodiscard]]
            Reference<T> get() const {
                return *std::get<Pointer<T>>(_pointer);
            }

            /// The element as a T, or null if it is of another type.
            template<typename T> requires one_of<T, Ts...>
            [[nodiscard]]
            Pointer<T> get_if() const noexcept {
                const auto* pointer = std::get_if<Pointer<T>>(&_pointer);
                return pointer != nullptr ? *pointer : nullptr;
            }

            /// Calls `f` with the element as its own type; `f` must return the same type for all of Ts.
            template<typename F>
            decltype(auto) visit(F&& f) const {
                return std::visit([&](auto* element) -> decltype(auto) { return std::invoke(std::forward<F>(f), *element); }, _pointer);
            }

            /// True if both refer to the same element.
            friend bool operator==(const Ref&, const Ref&) = default;

        private:
            friend class Ref<!Const>;

            std::variant<Pointer<Ts>...> _pointer;
        };

        /// Bidirectional iterator over every element, type by type. Dereferences to a Ref.
        template<bool Const>
        class Iterator final {
            using Owner = std::conditional_t<Const, const BasicMultiHive, BasicMultiHive>;

            template<typename T>
            using HiveIterator = std::conditional_t<Const, typename hive_type<T>::const_iterator, typename hive_type<T>::iterator>;

            using Position = std::variant<HiveIterator<Ts>...>;

        public:
            using iterator_concept = std::bidirectional_iterator_tag;
            using iterator_category = std::input_iterator_tag; // a proxy reference rules out the stronger legacy categories
            using value_type = Ref<Const>;
            using reference = Ref<Const>;
            using difference_type = std::ptrdiff_t;

            Iterator() noexcept = default;

            /// iterator converts to const_iterator.
            template<bool OtherConst> requires (Const && !OtherConst)
            Iterator(const Iterator<OtherConst>& other) noexcept:
                _owner(other._owner),
                _position(std::visit([]<typename It>(const It& it) {
                    return Position(std::in_place_index<ITERATOR_INDEX<It>>, it);
                }, other._position)) {}

            // The Hive iterators never throw, so neither can the variant (it never becomes valueless).

            [[nodiscard]]
            reference operator*() const noexcept {
                return std::visit([](const auto& it) { return reference(*it); }, _position);
            }

            /// One dispatch per step: advance within the type, and check for its end on the way.
            Iterator& operator++() noexcept {
                const bool exhausted = std::visit([this]<typename It>(It& it) {
                    ++it;
                    return it == this->template hive_at<ITERATOR_INDEX<It>>().end();
                }, _position);
                if (exhausted) {
                    next_type();
                }
                return *this;
            }

            Iterator operator++(int) noexcept {
                Iterator copy = *this;
                ++*this;
                return copy;
            }

            Iterator& operator--() noexcept {
                while (!std::visit([this]<typename It>(It& it) {
                    if (it == this->template hive_at<ITERATOR_INDEX<It>>().begin()) {
                        return false;
                    }
                    --it;
                    return true;
                }, _position)) {
                    move_to_end(_position.index() - 1); // an element precedes, so some earlier type has one
                }
                return *this;
            }

            Iterator operator--(int) noexcept {
                Iterator copy = *this;
                --*this;
                return copy;
            }

            friend bool operator==(const Iterator& a, const Iterator& b) noexcept {
                return a._position == b._position;
            }

            /// Orders by type, then by Hive order within the type, like the iteration.
            friend std::strong_ordering operator<=>(const Iterator& a, const Iterator& b) noexcept {
                return a._position <=> b._position;
            }

        private:
            friend BasicMultiHive;
            friend class Iterator<!Const>;

            Iterator(Owner* owner, Position position) noexcept:
                _owner(owner),
                _position(std::move(position)) {}

            /// At `it`, an iterator of the I-th type's Hive; moved on to the next element if that is its end.
            template<std::size_t I>
            [[nodiscard]]
            static Iterator at(Owner* owner, const HiveIterator<TypeAt<I>> it) noexcept {
                Iterator result(owner, Position(std::in_place_index<I>, it));
                if (it == result.template hive_at<I>().end()) {
                    result.next_type();
                }
                return result;
            }

            template<std::size_t I>
            [[nodiscard]]
            auto& hive_at() const noexcept {
                return _owner->template hive<TypeAt<I>>();
            }

            /// From the end of the current type's Hive to the first element of a later type, or else to
            /// the end of the last type's Hive: the end of the whole container.
            void next_type() noexcept {
                for (std::size_t index = _position.index() + 1; index < COUNT; ++index) {
                    bool found = false;
                    with_index(index, [&]<std::size_t I>(std::integral_constant<std::size_t, I>) {
                        auto& elements = this->template hive_at<I>(); // const only for a const_iterator
                        _position.template emplace<I>(elements.begin());
                        found = !elements.empty();
                    });
                    if (found) {
                        return;
                    }
                }
            }

            void move_to_end(const std::size_t index) noexcept {
                with_index(index, [this]<std::size_t I>(std::integral_constant<std::size_t, I>) {
                    _position.template emplace<I>(this->template hive_at<I>().end());
                });
            }

            Owner* _owner{};
            Position _position;
        };

        using allocator_type = Allocator;
        using size_type = std::size_t;
        using difference_type = std::ptrdiff_t;
        using reference = Ref<false>;
        using const_reference = Ref<true>;
        using iterator = Iterator<false>;
        using const_iterator = Iterator<true>;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        // ---- Construction -------------------------------------------------------------------

        BasicMultiHive() noexcept(noexcept(Allocator())):
            BasicMultiHive(Allocator()) {}

        explicit BasicMultiHive(const Allocator& alloc) noexcept:
            _hives(hive_type<Ts>(AllocatorFor<Ts>(alloc))...) {}

        /// Every type's Hive gets the same block capacity limits.
        explicit BasicMultiHive(const HiveLimits limits, const Allocator& alloc = Allocator()):
            _hives(hive_type<Ts>(limits, AllocatorFor<Ts>(alloc))...) {}

        BasicMultiHive(const std::initializer_list<std::variant<Ts...>> values, const Allocator& alloc = Allocator()):
            BasicMultiHive(alloc) {
            insert_range(values);
        }

        BasicMultiHive(const std::initializer_list<std::variant<Ts...>> values, const HiveLimits limits, const Allocator& alloc = Allocator()):
            BasicMultiHive(limits, alloc) {
            insert_range(values);
        }

        template<std::ranges::input_range R>
        BasicMultiHive(std::from_range_t, R&& range, const Allocator& alloc = Allocator()):
            BasicMultiHive(alloc) {
            insert_range(std::forward<R>(range));
        }

        template<std::ranges::input_range R>
        BasicMultiHive(std::from_range_t, R&& range, const HiveLimits limits, const Allocator& alloc = Allocator()):
            BasicMultiHive(limits, alloc) {
            insert_range(std::forward<R>(range));
        }

        BasicMultiHive(const BasicMultiHive&) = default;
        BasicMultiHive(BasicMultiHive&&) noexcept = default;

        // Allocator-extended copy and move: with allocator_type declared, std::uses_allocator holds,
        // so allocator-aware containers of MultiHives construct them this way.

        BasicMultiHive(const BasicMultiHive& other, const std::type_identity_t<Allocator>& alloc):
            _hives(hive_type<Ts>(other.template hive<Ts>(), AllocatorFor<Ts>(alloc))...) {}

        BasicMultiHive(BasicMultiHive&& other, const std::type_identity_t<Allocator>& alloc):
            _hives(hive_type<Ts>(std::move(other.template hive<Ts>()), AllocatorFor<Ts>(alloc))...) {}

        BasicMultiHive& operator=(const BasicMultiHive&) = default;
        BasicMultiHive& operator=(BasicMultiHive&&) = default;

        [[nodiscard]]
        allocator_type get_allocator() const noexcept {
            return allocator_type(std::get<0>(_hives).get_allocator());
        }

        // ---- Per-type access ----------------------------------------------------------------

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        hive_type<T>& hive() noexcept {
            return std::get<hive_type<T>>(_hives);
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        const hive_type<T>& hive() const noexcept {
            return std::get<hive_type<T>>(_hives);
        }

        // ---- Iterators ----------------------------------------------------------------------

        [[nodiscard]]
        iterator begin() noexcept {
            return iterator::template at<0>(this, std::get<0>(_hives).begin());
        }

        [[nodiscard]]
        const_iterator begin() const noexcept {
            return const_iterator::template at<0>(this, std::get<0>(_hives).begin());
        }

        [[nodiscard]]
        iterator end() noexcept {
            return iterator::template at<COUNT - 1>(this, std::get<COUNT - 1>(_hives).end());
        }

        [[nodiscard]]
        const_iterator end() const noexcept {
            return const_iterator::template at<COUNT - 1>(this, std::get<COUNT - 1>(_hives).end());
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

        /// Calls f(element) for every element, type by type, like the iteration but without Refs.
        template<typename F>
        void for_each(F&& f) {
            static_assert((std::invocable<F&, Ts&> && ...), "for_each needs a callable taking every type");
            std::apply([&](auto&... hives) { (for_each_in(hives, f), ...); }, _hives);
        }

        template<typename F>
        void for_each(F&& f) const {
            static_assert((std::invocable<F&, const Ts&> && ...), "for_each needs a callable taking every type");
            std::apply([&](const auto&... hives) { (for_each_in(hives, f), ...); }, _hives);
        }

        // ---- Capacity -----------------------------------------------------------------------

        [[nodiscard]]
        bool empty() const noexcept {
            return (hive<Ts>().empty() && ...);
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        bool empty() const noexcept {
            return hive<T>().empty();
        }

        [[nodiscard]]
        size_type size() const noexcept {
            return (hive<Ts>().size() + ...);
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        size_type size() const noexcept {
            return hive<T>().size();
        }

        [[nodiscard]]
        size_type capacity() const noexcept {
            return (hive<Ts>().capacity() + ...);
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        size_type capacity() const noexcept {
            return hive<T>().capacity();
        }

        template<typename T> requires one_of<T, Ts...>
        void reserve(const size_type n) {
            hive<T>().reserve(n);
        }

        void shrink_to_fit() {
            (hive<Ts>().shrink_to_fit(), ...);
        }

        void trim_capacity() noexcept {
            (hive<Ts>().trim_capacity(), ...);
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        HiveLimits block_capacity_limits() const noexcept {
            return hive<T>().block_capacity_limits();
        }

        [[nodiscard]]
        static constexpr HiveLimits block_capacity_default_limits() noexcept {
            return hive_type<TypeAt<0>>::block_capacity_default_limits();
        }

        [[nodiscard]]
        static constexpr HiveLimits block_capacity_hard_limits() noexcept {
            return hive_type<TypeAt<0>>::block_capacity_hard_limits();
        }

        /// Reshapes every type's Hive in turn. If one throws, it is left as it was, but the types
        /// before it in Ts stay reshaped.
        void reshape(const HiveLimits limits) {
            (hive<Ts>().reshape(limits), ...);
        }

        // ---- Modifiers ----------------------------------------------------------------------

        template<typename T, typename... Args> requires one_of<T, Ts...>
        typename hive_type<T>::iterator emplace(Args&&... args) {
            return hive<T>().emplace(std::forward<Args>(args)...);
        }

        template<typename U> requires one_of<std::remove_cvref_t<U>, Ts...>
        typename hive_type<std::remove_cvref_t<U>>::iterator insert(U&& value) {
            return hive<std::remove_cvref_t<U>>().insert(std::forward<U>(value));
        }

        /// Inserts the alternative `value` holds.
        iterator insert(const std::variant<Ts...>& value) {
            return std::visit([this](const auto& item) { return this->to_iterator(this->insert(item)); }, value);
        }

        iterator insert(std::variant<Ts...>&& value) {
            return std::visit([this](auto&& item) { return this->to_iterator(this->insert(std::move(item))); }, std::move(value));
        }

        /// Inserts a range of one of Ts, or of std::variant<Ts...>.
        template<std::ranges::input_range R>
        void insert_range(R&& range) {
            using Value = std::ranges::range_value_t<R>;
            if constexpr (one_of<Value, Ts...>) {
                hive<Value>().insert_range(std::forward<R>(range));
            } else {
                static_assert(std::same_as<Value, std::variant<Ts...>>, "insert_range needs a range of one of the types, or of their variant");
                for (auto&& value: range) {
                    insert(std::forward<decltype(value)>(value));
                }
            }
        }

        // The typed erases' return types are deduced: MSVC substitutes into a return type
        // spelled out before it checks the constraints, and TypeAt<> of another iterator's
        // ITERATOR_INDEX, COUNT, fails there instead of only removing them from overloads.

        /// Typed erase: returns the iterator following the element in its own Hive.
        template<typename It> requires IS_HIVE_ITERATOR<It>
        auto erase(const It position) {
            return std::get<ITERATOR_INDEX<It>>(_hives).erase(position);
        }

        /// Typed range erase. As with Hive, either end may be an iterator or a const_iterator.
        template<typename First, typename Last> requires IS_HIVE_ITERATOR<First> && (ITERATOR_INDEX<First> == ITERATOR_INDEX<Last>)
        auto erase(const First first, const Last last) {
            return std::get<ITERATOR_INDEX<First>>(_hives).erase(first, last);
        }

        /// Returns the iterator following the element over the whole container.
        iterator erase(const const_iterator position) {
            return std::visit([this]<typename It>(const It& it) {
                constexpr std::size_t I = ITERATOR_INDEX<It>;
                return iterator::template at<I>(this, std::get<I>(this->_hives).erase(it));
            }, position._position);
        }

        /// Hands each type's part of [first, last) to that type's Hive in one call, so a type covered
        /// whole is cleared rather than erased element by element.
        iterator erase(const const_iterator first, const const_iterator last) {
            const bool to_end = last == cend(); // before erasing: erasing from the last type moves end()
            const std::size_t from = first._position.index();
            const std::size_t to = last._position.index();
            for (std::size_t index = from; index <= to; ++index) {
                with_index(index, [&]<std::size_t I>(std::integral_constant<std::size_t, I>) {
                    auto& elements = std::get<I>(_hives);
                    elements.erase(index == from ? std::get<I>(first._position) : elements.cbegin(),
                                   index == to ? std::get<I>(last._position) : elements.cend());
                });
            }
            return to_end ? end() : to_mutable(last);
        }

        void swap(BasicMultiHive& other) noexcept((noexcept(std::declval<hive_type<Ts>&>().swap(std::declval<hive_type<Ts>&>())) && ...)) {
            (hive<Ts>().swap(other.template hive<Ts>()), ...);
        }

        void clear() noexcept {
            (hive<Ts>().clear(), ...);
        }

        // ---- Operations ---------------------------------------------------------------------

        /// Splices every type's Hive in turn. If one throws, it is left as it was, but the types
        /// before it in Ts stay spliced.
        void splice(BasicMultiHive& other) {
            (hive<Ts>().splice(other.template hive<Ts>()), ...);
        }

        void splice(BasicMultiHive&& other) {
            splice(other);
        }

        template<typename T, typename Compare = std::less<T>> requires one_of<T, Ts...>
        void sort(Compare comp = Compare()) {
            hive<T>().sort(std::move(comp));
        }

        template<typename T, typename BinaryPredicate = std::equal_to<T>> requires one_of<T, Ts...>
        size_type unique(BinaryPredicate pred = BinaryPredicate()) {
            return hive<T>().unique(std::move(pred));
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        typename hive_type<T>::iterator get_iterator(const T* element) noexcept {
            return hive<T>().get_iterator(element);
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        typename hive_type<T>::const_iterator get_iterator(const T* element) const noexcept {
            return hive<T>().get_iterator(element);
        }

    private:
        template<typename H, typename F>
        static void for_each_in(H& elements, F& f) {
            elements.for_each(f);
        }

        template<typename It> requires IS_HIVE_ITERATOR<It>
        [[nodiscard]]
        iterator to_iterator(const It it) noexcept {
            return iterator::template at<ITERATOR_INDEX<It>>(this, it);
        }

        /// The iterator a const_iterator stands for: erasing the empty range at a position converts
        /// it in O(1), the usual idiom for containers.
        [[nodiscard]]
        iterator to_mutable(const const_iterator position) {
            return std::visit([this]<typename It>(const It& it) {
                return this->to_iterator(std::get<ITERATOR_INDEX<It>>(this->_hives).erase(it, it));
            }, position._position);
        }

        std::tuple<hive_type<Ts>...> _hives;
    };

    template<typename... Ts>
    using MultiHive = BasicMultiHive<std::allocator<std::byte>, Ts...>;

    template<typename Allocator, typename... Ts>
    void swap(BasicMultiHive<Allocator, Ts...>& a, BasicMultiHive<Allocator, Ts...>& b) noexcept(noexcept(a.swap(b))) {
        a.swap(b);
    }

    /// Erases every element, of any type, for which pred(element) is true. Returns the number erased.
    template<typename Allocator, typename... Ts, typename Predicate>
    std::size_t erase_if(BasicMultiHive<Allocator, Ts...>& multi, Predicate pred) {
        return (scoof::erase_if(multi.template hive<Ts>(), std::ref(pred)) + ...);
    }

    /// Erases every element of type U equal to `value`. Returns the number erased.
    template<typename Allocator, typename... Ts, typename U> requires one_of<U, Ts...>
    std::size_t erase(BasicMultiHive<Allocator, Ts...>& multi, const U& value) {
        return scoof::erase(multi.template hive<U>(), value);
    }

    namespace pmr {
        template<typename... Ts>
        using MultiHive = BasicMultiHive<std::pmr::polymorphic_allocator<std::byte>, Ts...>;
    }
}
