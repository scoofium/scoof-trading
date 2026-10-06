#pragma once

#include <functional>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"

namespace scoof::adapter {
    // What a venue's MarketFeed hands on, on the loop's thread; `LoadError` is the venue's
    // InstrumentLoadError.
    template<typename LoadError>
    struct MarketFeedCallbacks final {
        std::function<void(const QuoteTick&)> on_quote{};
        std::function<void(const TradeTick&)> on_trade{};
        // Closed bars only; the Bar's type is kept by MarketFeed for as long as it lives.
        std::function<void(const Bar&)> on_bar{};
        // A load of the instrument lists failed; it is tried again after a delay.
        std::function<void(const LoadError&)> on_instrument_error{};
    };
}
