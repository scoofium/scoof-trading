#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "adapter/common/feed/FeedOutage.h"
#include "adapter/common/feed/FeedSubscription.h"

namespace scoof::adapter::test {
    // A FeedOutage kept past its call, whose views it may not be.
    struct RecordedOutage final {
        explicit RecordedOutage(const FeedOutage& outage):
            stream(outage.stream),
            since(outage.since),
            until(outage.until),
            subscriptions(outage.subscriptions.begin(), outage.subscriptions.end()) {}

        std::string stream;
        std::chrono::milliseconds since;
        std::optional<std::chrono::milliseconds> until;
        std::vector<FeedSubscription> subscriptions;
    };
}
