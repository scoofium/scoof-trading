#pragma once

#include <format>
#include <string>
#include <string_view>

#include "adapter/binance/protocol/enums/KlineInterval.h"

namespace scoof::binance {
    // The names of the market streams, subscribed to on the route their comment says, see
    // Endpoints.h. Binance writes a symbol in them in lower case: "btcusdt@aggTrade".

    namespace details {
        // "<symbol in lower case><suffix>".
        [[nodiscard]]
        inline std::string stream_name(const std::string_view symbol, const std::string_view suffix) {
            std::string name;
            name.reserve(symbol.size() + suffix.size());
            for (const char c: symbol) {
                name.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
            }
            name.append(suffix);
            return name;
        }
    }

    // Public: the best bid and ask, as each changes.
    [[nodiscard]]
    inline std::string book_ticker_stream(const std::string_view symbol) {
        return details::stream_name(symbol, "@bookTicker");
    }

    // Public: the changes of the book, every 100 ms.
    [[nodiscard]]
    inline std::string depth_stream(const std::string_view symbol) {
        return details::stream_name(symbol, "@depth@100ms");
    }

    // Market: the trades, aggregated.
    [[nodiscard]]
    inline std::string agg_trade_stream(const std::string_view symbol) {
        return details::stream_name(symbol, "@aggTrade");
    }

    // Market: the mark price and funding, every second.
    [[nodiscard]]
    inline std::string mark_price_stream(const std::string_view symbol) {
        return details::stream_name(symbol, "@markPrice@1s");
    }

    // Market: the liquidations, the largest of each second.
    [[nodiscard]]
    inline std::string force_order_stream(const std::string_view symbol) {
        return details::stream_name(symbol, "@forceOrder");
    }

    // Market: the klines of `interval`.
    [[nodiscard]]
    inline std::string kline_stream(const std::string_view symbol, const KlineInterval interval) {
        return details::stream_name(symbol, std::format("@kline_{}", to_string(interval)));
    }
}
