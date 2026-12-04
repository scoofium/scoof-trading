#pragma once

#include <cstddef>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "model/bar/BarType.h"
#include "tools/str/CStringMap.h"

namespace scoof::adapter::details {
    // The bar types a market feed serves, and those subscribed to. A bar type is kept for good
    // from its first use, as the bars made of it refer to it. Subscriptions are counted per
    // bar type and per topic, the venue's stream of klines or candles, which several bar types
    // may share: 60-MINUTE and 1-HOUR bars are made of the same ones.
    class BarSubscriptions final {
    public:
        // The bar types subscribed to on a topic, with their counts.
        using Subscribed = std::unordered_map<const BarType*, std::size_t>;

        // The bar type written `key`, kept from its first use: nothing for one that does not
        // parse, is not of external data, or `served` rejects.
        const BarType* intern(std::string_view key, const std::function<bool(const BarType&)>& served);

        // The bar type written `key`, if intern() has kept it.
        [[nodiscard]]
        const BarType* find(std::string_view key) const;

        void subscribe(std::string_view topic, const BarType& type);

        // False, changing nothing, if `type` is not subscribed to on `topic`.
        [[nodiscard]]
        bool unsubscribe(std::string_view topic, const BarType& type);

        // The bar types subscribed to on `topic`; null if none is.
        [[nodiscard]]
        const Subscribed* subscribed(std::string_view topic) const;

        // Forgets the subscriptions; the bar types stay, as bars made of them may still live.
        void clear() noexcept {
            _by_topic.clear();
        }

    private:
        std::deque<BarType> _types;
        CStringMap<const BarType*> _by_key;
        CStringMap<Subscribed> _by_topic;
    };
}
