#pragma once

#include <string>

#include "adapter/common/feed/FeedData.h"

namespace scoof::adapter {
    // One subscription of a market feed, as its subscribe_*() was given it: the data, and the
    // key, an instrument id, or for bars the written bar type.
    struct FeedSubscription final {
        FeedData data;
        std::string key;

        bool operator==(const FeedSubscription&) const = default;
        auto operator<=>(const FeedSubscription&) const = default;
    };
}
