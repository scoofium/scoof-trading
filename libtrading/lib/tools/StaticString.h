#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string_view>

namespace scoof {
    template <std::uint8_t MAX>
    class StaticString final {
        static_assert(MAX > 0, "StaticString needs room for at least one character");

    public:
        using value_type = char;
        using size_type = std::uint8_t;
        using iterator = char*;
        using const_iterator = const char*;

        constexpr StaticString() noexcept:
            _size(0),
            _data{} {}

        // A literal is checked against the capacity at compile time, so the common
        // StaticString<8> symbol = "BTCUSDT" needs no error handling.
        template<std::size_t N> requires (N > 0 && N - 1 <= MAX)
        constexpr StaticString(const char (&literal)[N]) noexcept:
            _size(static_cast<std::uint8_t>(N - 1)),
            _data{} {
            for (std::size_t i = 0; i + 1 < N; ++i) {
                _data[i] = literal[i];
            }
        }

        [[nodiscard]]
        static constexpr std::optional<StaticString> from(const std::string_view text) noexcept {
            if (text.size() > MAX) {
                return std::nullopt;
            }

            return from_unchecked(text);
        }

        [[nodiscard]]
        static constexpr StaticString from_unchecked(const std::string_view text) noexcept {
            StaticString result;
            result.unchecked_append(text);
            return result;
        }

        // Keeps the leading MAX characters instead of rejecting the input.
        [[nodiscard]]
        static constexpr StaticString truncated(const std::string_view text) noexcept {
            StaticString result;
            result.unchecked_append(text.substr(0, MAX));
            return result;
        }

        [[nodiscard]]
        constexpr std::string_view view() const noexcept {
            return std::string_view(_data, _size);
        }

        [[nodiscard]]
        constexpr operator std::string_view() const noexcept {
            return view();
        }

        [[nodiscard]]
        constexpr std::uint8_t size() const noexcept {
            return _size;
        }

        [[nodiscard]]
        constexpr std::uint8_t length() const noexcept {
            return _size;
        }

        [[nodiscard]]
        constexpr bool empty() const noexcept {
            return _size == 0;
        }

        [[nodiscard]]
        constexpr bool full() const noexcept {
            return _size == MAX;
        }

        [[nodiscard]]
        static constexpr std::uint8_t capacity() noexcept {
            return MAX;
        }

        [[nodiscard]]
        static constexpr std::uint8_t max_size() noexcept {
            return MAX;
        }

        [[nodiscard]]
        constexpr char* data() noexcept {
            return _data;
        }

        [[nodiscard]]
        constexpr const char* data() const noexcept {
            return _data;
        }

        [[nodiscard]]
        constexpr iterator begin() noexcept {
            return _data;
        }

        [[nodiscard]]
        constexpr iterator end() noexcept {
            return _data + _size;
        }

        [[nodiscard]]
        constexpr const_iterator begin() const noexcept {
            return _data;
        }

        [[nodiscard]]
        constexpr const_iterator end() const noexcept {
            return _data + _size;
        }

        [[nodiscard]]
        constexpr const_iterator cbegin() const noexcept {
            return begin();
        }

        [[nodiscard]]
        constexpr const_iterator cend() const noexcept {
            return end();
        }

        // Undefined for index >= size(), as in the standard containers; at() checks.
        [[nodiscard]]
        constexpr char& operator[](const std::size_t index) noexcept {
            return _data[index];
        }

        [[nodiscard]]
        constexpr const char& operator[](const std::size_t index) const noexcept {
            return _data[index];
        }

        [[nodiscard]]
        constexpr std::optional<char> at(const std::size_t index) const noexcept {
            if (index >= _size) {
                return std::nullopt;
            }

            return _data[index];
        }

        // Undefined on an empty string.
        [[nodiscard]]
        constexpr char front() const noexcept {
            return _data[0];
        }

        [[nodiscard]]
        constexpr char back() const noexcept {
            return _data[_size - 1];
        }

        [[nodiscard]]
        constexpr bool starts_with(const std::string_view prefix) const noexcept {
            return view().starts_with(prefix);
        }

        [[nodiscard]]
        constexpr bool ends_with(const std::string_view suffix) const noexcept {
            return view().ends_with(suffix);
        }

        [[nodiscard]]
        constexpr bool contains(const std::string_view needle) const noexcept {
            return view().contains(needle);
        }

        constexpr void clear() noexcept {
            zero_range(0, _size);
            _size = 0;
        }

        // All or nothing: a value that does not fit leaves the string untouched.
        [[nodiscard]]
        constexpr bool assign(const std::string_view text) noexcept {
            if (text.size() > MAX) {
                return false;
            }

            clear();
            unchecked_append(text);
            return true;
        }

        [[nodiscard]]
        constexpr bool append(const std::string_view text) noexcept {
            if (text.size() > static_cast<std::size_t>(MAX - _size)) {
                return false;
            }

            unchecked_append(text);
            return true;
        }

        [[nodiscard]]
        constexpr bool push_back(const char symbol) noexcept {
            if (full()) {
                return false;
            }

            _data[_size] = symbol;
            _size = static_cast<std::uint8_t>(_size + 1);
            return true;
        }

        [[nodiscard]]
        constexpr bool pop_back() noexcept {
            if (empty()) {
                return false;
            }

            _size = static_cast<std::uint8_t>(_size - 1);
            _data[_size] = '\0';
            return true;
        }

        // Shrinks to new_size; growing is rejected because there is nothing to grow with.
        [[nodiscard]]
        constexpr bool resize(const std::size_t new_size) noexcept {
            if (new_size > _size) {
                return false;
            }

            const std::uint8_t kept = static_cast<std::uint8_t>(new_size);
            zero_range(kept, _size);
            _size = kept;
            return true;
        }

        // Two StaticStrings compare by value whatever their capacities. The overloads
        // are spelled out because relying on the std::string_view ones below would be
        // ambiguous with their reversed forms once the capacities differ.
        template<std::uint8_t OTHER>
        [[nodiscard]]
        friend constexpr bool operator==(const StaticString& lhs, const StaticString<OTHER>& rhs) noexcept {
            return lhs.view() == rhs.view();
        }

        template<std::uint8_t OTHER>
        [[nodiscard]]
        friend constexpr std::strong_ordering operator<=>(const StaticString& lhs, const StaticString<OTHER>& rhs) noexcept {
            return lhs.view() <=> rhs.view();
        }

        // Comparison otherwise goes through std::string_view, which covers literals,
        // std::string and std::string_view itself.
        [[nodiscard]]
        friend constexpr bool operator==(const StaticString& lhs, const std::string_view rhs) noexcept {
            return lhs.view() == rhs;
        }

        [[nodiscard]]
        friend constexpr std::strong_ordering operator<=>(const StaticString& lhs, const std::string_view rhs) noexcept {
            return lhs.view() <=> rhs;
        }

    private:
        constexpr void unchecked_append(const std::string_view text) noexcept {
            std::uint8_t cursor = _size;
            for (const char symbol : text) {
                _data[cursor] = symbol;
                cursor = static_cast<std::uint8_t>(cursor + 1);
            }

            _size = cursor;
        }

        // Restores the '\0' tail over characters that are no longer part of the value.
        constexpr void zero_range(const std::uint8_t first, const std::uint8_t last) noexcept {
            for (std::uint8_t i = first; i < last; ++i) {
                _data[i] = '\0';
            }
        }

        std::uint8_t _size;
        char _data[MAX]; //TODO: do not zero-initialize this in constructors
    };

    template<std::size_t N> requires (N > 0 && N - 1 <= std::numeric_limits<std::uint8_t>::max())
    StaticString(const char (&)[N]) -> StaticString<static_cast<std::uint8_t>(N - 1)>;
}

namespace std {
    template<std::uint8_t MAX>
    struct hash<scoof::StaticString<MAX>> {
        // Hashes like the equivalent std::string_view, so a StaticString key can be
        // looked up by view in a transparent hash container.
        [[nodiscard]]
        std::size_t operator()(const scoof::StaticString<MAX>& value) const noexcept {
            return std::hash<std::string_view>{}(value.view());
        }
    };
}
