#pragma once

#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <string_view>

#include "model/domain/Timestamp.h"

namespace scoof {
    /**
     * Describes how a market data type flows through the DataEngine. Specialize it per type:
     *
     *     template<> struct DataTraits<QuoteTick> {
     *         static constexpr std::string_view name = "quotes";  // topic "data.quotes.<key>"
     *         static std::string_view key(const QuoteTick& q) noexcept { return q.instrument_id().value(); }
     *     };
     *
     * The type itself must expose ts_venue(), as every scoof::Message does.
     */
    template<typename T>
    struct DataTraits;

    template<typename T>
    concept MarketData = requires(const T& data) {
        { DataTraits<T>::name } -> std::convertible_to<std::string_view>;
        { DataTraits<T>::key(data) } -> std::convertible_to<std::string_view>;
        { data.ts_venue() } -> std::convertible_to<VenueTime>;
    };

    namespace detail {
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
