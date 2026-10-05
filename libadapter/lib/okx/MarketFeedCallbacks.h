#pragma once

#include <functional>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "okx/InstrumentLoadError.h"

namespace scoof::adapter::okx {
    // What MarketFeed hands on, on the loop's thread.
    struct MarketFeedCallbacks final {
        std::function<void(const QuoteTick&)> on_quote{};
        std::function<void(const TradeTick&)> on_trade{};
        // Closed bars only; the Bar's type is kept by MarketFeed for as long as it lives.
        std::function<void(const Bar&)> on_bar{};
        // A load of the instrument lists failed; it is tried again after a delay.
        std::function<void(const InstrumentLoadError&)> on_instrument_error{};
    };
}
