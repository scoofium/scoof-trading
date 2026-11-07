#include "adapter/common/details/StreamOutage.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace scoof::adapter::details {
    void StreamOutage::track(const std::string_view topic, const FeedData data, const std::string_view key) {
        FeedSubscription subscription{.data = data, .key = data == FeedData::Bars ? std::string() : std::string(key)};
        auto found = _topics.find(topic);
        if (found == _topics.end()) {
            found = _topics.emplace(std::string(topic), std::vector<FeedSubscription>{}).first;
        }
        if (!std::ranges::contains(found->second, subscription)) {
            found->second.push_back(std::move(subscription));
        }
    }

    void StreamOutage::untrack(const std::string_view topic, const std::string_view key) {
        if (const auto found = _topics.find(topic); found != _topics.end()) {
            std::erase_if(found->second, [&](const FeedSubscription& subscription) { return subscription.key == key; });
        }
    }

    void StreamOutage::connected(const std::chrono::milliseconds now, const std::function<void(const FeedOutage&)>& on_reconnected) {
        _connected = true;
        if (!_since) {
            return;
        }
        const auto since = *_since;
        _since.reset();
        // Moved out first, so that a callback that subscribes anew changes nothing it is shown.
        const auto lost = std::move(_lost);
        _lost.clear();
        if (on_reconnected) {
            on_reconnected(FeedOutage{.stream = _stream, .since = since, .until = now, .subscriptions = lost});
        }
    }

    void StreamOutage::disconnected(const std::chrono::milliseconds now, const StreamConnection& connection, const BarSubscriptions& bars,
                                    const std::function<void(const FeedOutage&)>& on_disconnected) {
        if (!_connected) {
            return; // never connected, or down already: each attempt to connect again fails alike
        }
        _connected = false;
        _since = now;

        // Topics since unsubscribed from carry nothing more: forgotten now, as they are found.
        std::erase_if(_topics, [&](const auto& entry) { return !connection.subscribed(entry.first); });
        _lost.clear();
        for (const auto& [topic, subscriptions]: _topics) {
            for (const auto& subscription: subscriptions) {
                if (subscription.data != FeedData::Bars) {
                    _lost.push_back(subscription);
                } else if (const auto* types = bars.subscribed(topic)) {
                    for (const auto& [type, count]: *types) {
                        _lost.push_back({.data = FeedData::Bars, .key = type->to_string()});
                    }
                }
            }
        }
        // The maps keep no order of their own: sorted, the same outage is told the same way.
        std::ranges::sort(_lost);

        if (on_disconnected) {
            on_disconnected(FeedOutage{.stream = _stream, .since = now, .until = std::nullopt, .subscriptions = _lost});
        }
    }
}
