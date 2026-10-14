#pragma once

#include <functional>
#include <string_view>

#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter {
    // What a venue's MarketFeed hands on, on the loop's thread; `LoadError` is the venue's
    // InstrumentLoadError.
    template<typename LoadError>
    struct MarketFeedCallbacks final {
        std::function<void(const QuoteTick&)> on_quote{};
        std::function<void(const TradeTick&)> on_trade{};
        // Closed bars only; the Bar's type is kept by MarketFeed for as long as it lives.
        std::function<void(const Bar&)> on_bar{};
        // Changes to an order book, from a snapshot on; see the feed's subscribe_book().
        std::function<void(const OrderBookDeltas&)> on_book{};
        // A perpetual's funding rate, each time it or its funding time changes; see the feed's
        // subscribe_funding().
        std::function<void(const FundingRate&)> on_funding{};
        // The venue has no `topic`, e.g. "orderbook.1.NOSUCHUSDT": of an instrument it does not
        // list, or not in that category. The subscription is dropped, and not asked for again.
        std::function<void(std::string_view topic)> on_refused{};
        // A load of the instrument lists failed; it is tried again after a delay.
        std::function<void(const LoadError&)> on_instrument_error{};
    };
}
