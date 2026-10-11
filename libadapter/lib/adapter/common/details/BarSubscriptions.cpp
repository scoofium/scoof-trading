#include "adapter/common/details/BarSubscriptions.h"

namespace scoof::adapter::details {
    const BarType* BarSubscriptions::intern(const std::string_view key, const std::function<bool(const BarType&)>& served) {
        if (const BarType* known = find(key)) {
            return known;
        }
        const auto parsed = BarType::from(key);
        if (!parsed || parsed->source() != AggregationSource::External || !served(*parsed)) {
            return nullptr;
        }
        const BarType& type = _types.emplace_back(*parsed);
        _by_key.emplace(std::string(key), &type);
        return &type;
    }

    const BarType* BarSubscriptions::find(const std::string_view key) const {
        const auto it = _by_key.find(key);
        return it != _by_key.end() ? it->second : nullptr;
    }

    void BarSubscriptions::subscribe(const std::string_view topic, const BarType& type) {
        auto it = _by_topic.find(topic);
        if (it == _by_topic.end()) {
            it = _by_topic.emplace(std::string(topic), Subscribed{}).first;
        }
        ++it->second[&type];
    }

    bool BarSubscriptions::unsubscribe(const std::string_view topic, const BarType& type) {
        const auto by_topic = _by_topic.find(topic);
        if (by_topic == _by_topic.end()) {
            return false;
        }
        const auto count = by_topic->second.find(&type);
        if (count == by_topic->second.end()) {
            return false;
        }
        if (--count->second == 0) {
            by_topic->second.erase(count);
            if (by_topic->second.empty()) {
                _by_topic.erase(by_topic);
            }
        }
        return true;
    }

    const BarSubscriptions::Subscribed* BarSubscriptions::subscribed(const std::string_view topic) const {
        const auto it = _by_topic.find(topic);
        return it != _by_topic.end() ? &it->second : nullptr;
    }
}
