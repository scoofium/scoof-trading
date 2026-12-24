#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "tools/Config.h"

namespace scoof::details {
    // The length of a char array read as a C string: up to its first NUL, and at most N - 1, so
    // that a literal's terminator is never counted. A buffer filled by snprintf converts as the
    // string it holds, not as all of its bytes.
    template<std::size_t N>
    [[nodiscard]]
    constexpr std::size_t c_string_length(const char (&chars)[N]) noexcept {
        return static_cast<std::size_t>(std::find(chars, chars + (N - 1), '\0') - chars);
    }

    // A string of up to MAX characters stored inline, mutable within that capacity; CString<MAX>
    // adds what has to return or compare CStrings. The size byte packs in front of the
    // characters, so a 7-character symbol is one word.
    template<std::size_t MAX>
    class BaseString {
        static_assert(MAX > 0, "a fixed CString needs room for at least one character");
        static_assert(MAX <= std::numeric_limits<std::uint8_t>::max(), "a fixed CString holds at most 255 characters");

    public:
        using value_type = char;
        using size_type = std::size_t; // stored in one byte, returned wide so it prints as a number
        using iterator = char*;
        using const_iterator = const char*;

        // The characters past size() are left uninitialized at run time; constant evaluation,
        // which needs every byte set, zeroes them.
        constexpr BaseString() noexcept:
            _size(0) {
            if consteval {
                std::fill_n(_data, MAX, '\0');
            }
        }

        // An array that fits is checked against the capacity at compile time, so the common
        // CString<8> symbol = "BTCUSDT" needs no error handling. It converts as a C string, up to
        // its first NUL; text with NULs inside goes through from().
        template<std::size_t N> requires (N > 0 && N - 1 <= MAX)
        constexpr BaseString(const char (&literal)[N]) noexcept:
            BaseString() {
            unchecked_append(std::string_view(literal, c_string_length(literal)));
        }

        [[nodiscard]]
        constexpr std::string_view view() const noexcept {
            // All that the compiler can see of the size is a byte, which holds up to 255, whatever
            // MAX is: without this, it keeps the paths of longer texts than fit, and GCC's
            // link-time optimization warned of what one of them would read.
            const std::size_t size = _size;
            SCOOF_ASSUME(size <= MAX);
            return std::string_view(_data, size);
        }

        [[nodiscard]]
        constexpr operator std::string_view() const noexcept {
            return view();
        }

        [[nodiscard]]
        constexpr std::size_t size() const noexcept {
            return _size;
        }

        [[nodiscard]]
        constexpr std::size_t length() const noexcept {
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
        static constexpr std::size_t capacity() noexcept {
            return MAX;
        }

        [[nodiscard]]
        static constexpr std::size_t max_size() noexcept {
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
            return true;
        }

        // Shrinks to new_size; growing is rejected because there is nothing to grow with.
        [[nodiscard]]
        constexpr bool resize(const std::size_t new_size) noexcept {
            if (new_size > _size) {
                return false;
            }

            _size = static_cast<std::uint8_t>(new_size);
            return true;
        }

    protected:
        constexpr void unchecked_append(const std::string_view text) noexcept {
            std::copy_n(text.data(), text.size(), _data + _size);
            _size = static_cast<std::uint8_t>(_size + text.size());
        }

    private:
        std::uint8_t _size;
        char _data[MAX];
    };
}
