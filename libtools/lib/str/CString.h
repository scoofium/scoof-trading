#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <type_traits>
#include <optional>
#include <string_view>

#include "str/DynSize.h"
#include "str/details/StringHash.h"
#include "str/details/BaseStringStatic.h"
#include "str/details/RaiiString.h"

namespace scoof {
    // A string in one of two strategies, picked by its capacity:
    //
    // - CString<N>, N <= 255: up to N characters inline, mutable within that capacity, trivially
    //   copyable and usable in constant expressions; it never allocates. Values that may not fit
    //   go through from(), which rejects them, or truncated(). The characters are not
    //   NUL-terminated.
    // - CString<> (N = DYN_SIZE): immutable, of any length. Up to 14 characters inline in its 16
    //   bytes; longer ones in a heap block shared by every copy, so a copy costs at most an atomic
    //   increment. NUL-terminated, see c_str().
    //
    // All CStrings compare and hash by value, with each other and with anything that converts to
    // std::string_view.
    template<std::size_t N = DYN_SIZE>
    class CString final: public details::BaseString<N> {
        using Base = details::BaseString<N>;

    public:
        using Base::Base;

        [[nodiscard]]
        static constexpr std::optional<CString> from(const std::string_view text) noexcept requires (N != DYN_SIZE) {
            if (text.size() > N) {
                return std::nullopt;
            }

            return from_unchecked(text);
        }

        // Undefined when `text` does not fit.
        [[nodiscard]]
        static constexpr CString from_unchecked(const std::string_view text) noexcept requires (N != DYN_SIZE) {
            CString result;
            result.unchecked_append(text);
            return result;
        }

        // Keeps the leading N characters instead of rejecting the input.
        [[nodiscard]]
        static constexpr CString truncated(const std::string_view text) noexcept requires (N != DYN_SIZE) {
            return from_unchecked(text.substr(0, N));
        }

        // Two CStrings compare by value whatever their capacities. The overloads are spelled out
        // because relying on the std::string_view ones below would be ambiguous with their
        // reversed forms once the capacities differ.
        template<std::size_t OTHER>
        [[nodiscard]]
        friend constexpr bool operator==(const CString& lhs, const CString<OTHER>& rhs) noexcept {
            if constexpr (N == DYN_SIZE && OTHER == DYN_SIZE) {
                // Copies share their characters: no need to compare them.
                if (lhs.data() == rhs.data()) {
                    return lhs.size() == rhs.size();
                }
            }
            return lhs.view() == rhs.view();
        }

        template<std::size_t OTHER>
        [[nodiscard]]
        friend constexpr std::strong_ordering operator<=>(const CString& lhs, const CString<OTHER>& rhs) noexcept {
            return lhs.view() <=> rhs.view();
        }

        // Comparison otherwise goes through std::string_view, which covers literals,
        // std::string and std::string_view itself.
        [[nodiscard]]
        friend constexpr bool operator==(const CString& lhs, const std::string_view rhs) noexcept {
            return lhs.view() == rhs;
        }

        [[nodiscard]]
        friend constexpr std::strong_ordering operator<=>(const CString& lhs, const std::string_view rhs) noexcept {
            return lhs.view() <=> rhs;
        }
    };

    // A literal picks the capacity: inline and exactly its length when that is 1 to 255, else
    // the immutable kind, which holds "" without allocating.
    template<std::size_t N> requires (N > 1 && N - 1 <= std::numeric_limits<std::uint8_t>::max())
    CString(const char (&)[N]) -> CString<N - 1>;

    template<std::size_t N> requires (N == 1 || N - 1 > std::numeric_limits<std::uint8_t>::max())
    CString(const char (&)[N]) -> CString<DYN_SIZE>;
}

template<std::size_t N>
struct std::hash<scoof::CString<N>> {
    using is_transparent = void; // allows heterogeneous lookup by std::string_view
    
    // scoof::hash_bytes, so equal CStrings of any capacity hash alike, and as scoof::StringHash
    // does: use that for containers searched by std::string_view. It is not std::hash of the view.
    [[nodiscard]]
    std::size_t operator()(const scoof::CString<N>& value) const noexcept {
        return scoof::details::StringHash{}(value.view());
    }
};

// libstdc++ stores each element's hash in its unordered containers only for hashes it is told
// are slow, as it is for std::string's. Without that, a lookup rehashes the elements it passes:
// even with hash_bytes, lookups were 15-30% slower without the stored hashes.
#ifdef __GLIBCXX__
template<std::size_t N>
struct std::__is_fast_hash<std::hash<scoof::CString<N>>>: std::false_type {};
#endif

template<std::size_t N>
struct std::formatter<scoof::CString<N>>: std::formatter<std::string_view> {
    // A template, as std::formattable requires, so CStrings format inside ranges too.
    template<typename FormatContext>
    auto format(const scoof::CString<N>& value, FormatContext& context) const {
        return std::formatter<std::string_view>::format(value.view(), context);
    }
};
