#pragma once

#include <charconv>
#include <concepts>
#include <cstddef>
#include <format>
#include <iterator>
#include <limits>
#include <memory_resource>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "tools/str/CString.h"

namespace scoof {
    class CStream;

    namespace details {
        template<typename T>
        concept WideCharacter = std::same_as<T, wchar_t> || std::same_as<T, char8_t> ||
                                std::same_as<T, char16_t> || std::same_as<T, char32_t>;

        // Integers written as numbers, std::int8_t and std::uint8_t included. char is written as
        // a character, bool as a word, and the wide character types are rejected.
        template<typename T>
        concept StreamInteger = std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char> && !WideCharacter<T>;

        template<typename T>
        concept HasWriteTo = requires(CStream& out, const T& value) { write_to(out, value); };

        // Any other type, written by its write_to() or else its std::formatter. Arithmetic types,
        // pointers and text have overloads of their own, or are rejected on purpose.
        template<typename T>
        concept StreamExtension = !std::is_arithmetic_v<T> && !std::is_pointer_v<T> && !std::is_null_pointer_v<T> &&
                                  !std::convertible_to<const T&, std::string_view> &&
                                  (HasWriteTo<T> || std::formattable<T, char>);
    }

    // Builds text in a buffer taken from a memory resource, then hands it out as a view or as a
    // CString<>. Numbers are written with std::to_chars: locale independent, floating point in
    // the shortest form that reads back to the same value.
    //
    // Other types stream through, in order of preference:
    // - write_to(CStream&, const T&), found by argument-dependent lookup, so it is declared
    //   next to T;
    // - std::formatter<T>, as with format("{}", value).
    class CStream final {
    public:
        using allocator_type = std::pmr::polymorphic_allocator<char>;

        CStream() = default;

        // Also takes a std::pmr::memory_resource*, which converts to the allocator.
        explicit CStream(const allocator_type alloc) noexcept:
            m_buffer(alloc) {}

        void reserve(const std::size_t n) {
            m_buffer.reserve(n);
        }

        CStream& operator<<(const char c) {
            m_buffer.push_back(c);
            return *this;
        }

        CStream& operator<<(const std::string_view sv) {
            m_buffer.append(sv);
            return *this;
        }

        // Needed: without it a literal would pick the bool overload over std::string_view.
        CStream& operator<<(const char* str) {
            return *this << std::string_view(str);
        }

        CStream& operator<<(std::nullptr_t) = delete;

        // Would otherwise be narrowed to char.
        template<details::WideCharacter T>
        CStream& operator<<(T) = delete;

        // A template so that pointers and other types do not convert to bool.
        template<std::same_as<bool> T>
        CStream& operator<<(const T value) {
            return *this << (value ? std::string_view("true") : std::string_view("false"));
        }

        template<details::StreamInteger T>
        CStream& operator<<(const T value) {
            // digits10 + 1 digits at most, plus a sign.
            return write_chars<std::numeric_limits<T>::digits10 + 2>(value);
        }

        template<std::floating_point T>
        CStream& operator<<(const T value) {
            // Ample for the shortest form of any standard floating-point type, including
            // the sign, the exponent and "-inf" or "nan".
            return write_chars<64>(value);
        }

        template<details::StreamExtension T>
        CStream& operator<<(const T& value) {
            if constexpr (details::HasWriteTo<T>) {
                write_to(*this, value);
            } else {
                format("{}", value);
            }
            return *this;
        }

        // Appends as std::format would, without building a std::string first.
        template<typename... Args>
        CStream& format(const std::format_string<Args...> fmt, Args&&... args) {
            std::format_to(std::back_inserter(m_buffer), fmt, std::forward<Args>(args)...);
            return *this;
        }

        [[nodiscard]]
        const char* c_str() const noexcept {
            return m_buffer.c_str();
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return m_buffer.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return m_buffer.empty();
        }

        // Keeps the capacity, so the stream can be reused without allocating again.
        void clear() noexcept {
            m_buffer.clear();
        }

        [[nodiscard]]
        std::string_view view() const noexcept {
            return m_buffer;
        }

        // A copy of the text: the stream is left as it is.
        [[nodiscard]]
        CString<> build() const {
            return CString<>(view());
        }

    private:
        template<std::size_t CAPACITY, typename T>
        CStream& write_chars(const T value) {
            char buffer[CAPACITY];
            // Cannot fail: the buffer fits any value of T.
            const auto result = std::to_chars(buffer, buffer + CAPACITY, value);
            m_buffer.append(buffer, result.ptr);
            return *this;
        }

        std::pmr::string m_buffer;
    };
}
