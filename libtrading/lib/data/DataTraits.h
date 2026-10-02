#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <string_view>
#include <type_traits>

namespace scoof {
    /**
     * Describes how a market data type flows through the DataEngine. Specialize it per type:
     *
     *     template<> struct DataTraits<QuoteTick> {
     *         static constexpr std::string_view name = "quotes";  // topic "data.quotes.<key>"
     *         static std::string key(const QuoteTick& q) { return q.instrument_id().to_string(); }
     *     };
     *
     * The type itself must expose ts_event(), as every scoof::Message does.
     */
    template<typename T>
    struct DataTraits;

    template<typename T>
    concept MarketData = requires(const T& data) {
        { DataTraits<T>::name } -> std::convertible_to<std::string_view>;
        { DataTraits<T>::key(data) } -> std::convertible_to<std::string_view>;
        { data.ts_event() } -> std::convertible_to<std::chrono::milliseconds>;
    };

    namespace detail {
        template<typename T, typename... Ts>
        inline constexpr bool one_of = (std::same_as<T, Ts> || ...);

        /// Position of T in Ts, or sizeof...(Ts) if T is not one of them.
        template<typename T, typename... Ts>
        consteval std::size_t index_of() noexcept {
            constexpr std::array<bool, sizeof...(Ts)> same{std::same_as<T, Ts>...};
            return static_cast<std::size_t>(std::ranges::find(same, true) - same.begin());
        }

        template<typename T, typename... Rest>
        consteval bool distinct_types() noexcept {
            if constexpr (sizeof...(Rest) == 0) {
                return true;
            } else {
                return (!std::is_same_v<T, Rest> && ...) && distinct_types<Rest...>();
            }
        }

        template<typename... Ts>
        consteval bool distinct_names() noexcept {
            constexpr std::array<std::string_view, sizeof...(Ts)> names{std::string_view(DataTraits<Ts>::name)...};
            for (std::size_t a = 0; a < names.size(); ++a) {
                if (names[a].empty()) {
                    return false;
                }
                for (std::size_t b = a + 1; b < names.size(); ++b) {
                    if (names[a] == names[b]) {
                        return false;
                    }
                }
            }
            return true;
        }
    }
}
