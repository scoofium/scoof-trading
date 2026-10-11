#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "tools/str/DynSize.h"
#include "tools/str/details/BaseStringStatic.h"
#include "tools/str/details/RawBuffer.h"

namespace scoof::details {
    // An immutable string of any length; CString<> adds what has to compare CStrings. Up to 14
    // characters are stored inline; longer strings live in one heap block that every copy shares,
    // so copying never allocates and copies may be used and destroyed on any thread. The
    // characters are always NUL-terminated.
    template<>
    class BaseString<DYN_SIZE> {
    public:
        using value_type = char;
        using size_type = std::size_t;
        using const_pointer = const char*;
        using const_reference = const char&;
        using const_iterator = const char*;
        using iterator = const_iterator; // immutable

        constexpr BaseString() noexcept = default;

        // Allocates once, unless `text` fits inline. Throws std::length_error past max_size().
        explicit BaseString(const std::string_view text):
            _buffer(text.data(), text.size()) {}

        // A char array converts implicitly, as with a fixed CString, and as a C string: up to
        // its first NUL.
        template<std::size_t N> requires (N > 0)
        BaseString(const char (&literal)[N]):
            _buffer(literal, c_string_length(literal)) {}

        [[nodiscard]]
        static constexpr std::size_t max_size() noexcept {
            return RawBuffer::MAX_SIZE;
        }

        [[nodiscard]]
        std::string_view view() const noexcept {
            return {_buffer.data(), _buffer.size()};
        }

        [[nodiscard]]
        operator std::string_view() const noexcept {
            return view();
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _buffer.size();
        }

        [[nodiscard]]
        std::size_t length() const noexcept {
            return size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return size() == 0;
        }

        [[nodiscard]]
        const char* data() const noexcept {
            return _buffer.data();
        }

        [[nodiscard]]
        const char* c_str() const noexcept {
            return _buffer.data();
        }

        [[nodiscard]]
        const_iterator begin() const noexcept {
            return data();
        }

        [[nodiscard]]
        const_iterator end() const noexcept {
            return data() + size();
        }

        [[nodiscard]]
        const_iterator cbegin() const noexcept {
            return begin();
        }

        [[nodiscard]]
        const_iterator cend() const noexcept {
            return end();
        }

        // Undefined for index >= size(), as in the standard containers; at() checks.
        [[nodiscard]]
        const char& operator[](const std::size_t index) const noexcept {
            return data()[index];
        }

        [[nodiscard]]
        std::optional<char> at(const std::size_t index) const noexcept {
            if (index >= size()) {
                return std::nullopt;
            }

            return data()[index];
        }

        // Undefined on an empty string.
        [[nodiscard]]
        char front() const noexcept {
            return data()[0];
        }

        [[nodiscard]]
        char back() const noexcept {
            return data()[size() - 1];
        }

        [[nodiscard]]
        bool starts_with(const std::string_view prefix) const noexcept {
            return view().starts_with(prefix);
        }

        [[nodiscard]]
        bool ends_with(const std::string_view suffix) const noexcept {
            return view().ends_with(suffix);
        }

        [[nodiscard]]
        bool contains(const std::string_view needle) const noexcept {
            return view().contains(needle);
        }

        // True when both share one heap block; inline strings never do. For tests and diagnostics.
        [[nodiscard]]
        bool shares_storage_with(const BaseString& other) const noexcept {
            return _buffer.is_large() && data() == other.data();
        }

    private:
        RawBuffer _buffer;
    };
}
