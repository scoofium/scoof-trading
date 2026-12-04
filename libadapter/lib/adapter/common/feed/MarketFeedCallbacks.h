#pragma once

#include <functional>
#include <string_view>

#include "adapter/common/feed/FeedOutage.h"
#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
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
        // A position of a contract the venue liquidated, as it pushes them; see the feed's
        // subscribe_liquidations().
        std::function<void(const Liquidation&)> on_liquidation{};
        // The venue has no `topic`, e.g. "orderbook.1.NOSUCHUSDT": of an instrument it does not
        // list, or not in that category. The subscription is dropped, and not asked for again.
        // Binance refuses none: it takes a stream of a symbol it has not, and sends nothing on it.
        std::function<void(std::string_view topic)> on_refused{};
        // A load of the instrument lists failed; it is tried again after a delay.
        std::function<void(const LoadError&)> on_instrument_error{};
        // A stream that was connected lost its connection: what its subscriptions push is lost
        // until on_reconnected tells of the same stream, with the outage's end. Once an outage,
        // however many attempts to connect again fail; a stop() is none.
        std::function<void(const FeedOutage&)> on_disconnected{};
        // The stream of an outage on_disconnected told of is connected again, its subscriptions
        // sent: the outage, now with its end. Not for streams reset() destroys meanwhile.
        std::function<void(const FeedOutage&)> on_reconnected{};
    };
}
