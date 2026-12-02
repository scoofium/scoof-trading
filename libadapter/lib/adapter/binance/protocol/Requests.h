#pragma once

#include <concepts>
#include <cstdint>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace scoof::binance {
    // The text frames to send on the market streams. `id` comes back in the StreamResponse
    // that answers the request; Binance takes only unsigned whole numbers.

    template<typename R>
    concept StreamRange = std::ranges::input_range<R> && std::convertible_to<std::ranges::range_reference_t<R>, std::string_view>;

    namespace details {
        // {"method":method,"params":[...],"id":id}.
        [[nodiscard]]
        std::string stream_request(std::string_view method, std::span<const std::string_view> streams, std::uint64_t id);

        template<StreamRange R>
        [[nodiscard]]
        std::string stream_request(const std::string_view method, const R& streams, const std::uint64_t id) {
            std::vector<std::string_view> params;
            if constexpr (std::ranges::sized_range<const R>) {
                params.reserve(std::ranges::size(streams));
            }
            for (const auto& stream: streams) {
                params.emplace_back(stream);
            }
            return stream_request(method, std::span<const std::string_view>(params), id);
        }
    }

    // Subscribes to `streams`, e.g. from agg_trade_stream(), on the route they are of.
    template<StreamRange R>
    [[nodiscard]]
    std::string subscribe(const R& streams, const std::uint64_t id) {
        return details::stream_request("SUBSCRIBE", streams, id);
    }

    template<StreamRange R>
    [[nodiscard]]
    std::string unsubscribe(const R& streams, const std::uint64_t id) {
        return details::stream_request("UNSUBSCRIBE", streams, id);
    }
}
