#pragma once

#include <cstdint>
#include <functional>
#include <optional>

#include "adapter/common/feed/MarketFeedStats.h"

namespace scoof::adapter::details {
    // Hands `data`, converted from a venue's, to `callback`, counting it in `delivered`; or
    // counts it unconvertible when there is none: of an instrument not loaded, or that does not
    // fit it.
    template<typename T>
    void deliver(const std::optional<T>& data, const std::function<void(const T&)>& callback, std::uint64_t& delivered, MarketFeedStats& stats) {
        if (!data) {
            ++stats.unconvertible;
            return;
        }
        ++delivered;
        if (callback) {
            callback(*data);
        }
    }
}
