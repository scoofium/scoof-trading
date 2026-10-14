#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "adapter/common/details/StringHash.h"
#include "model/domain/Rate.h"

namespace scoof::adapter::details {
    // The funding rate last passed on of each instrument, by the venue's symbol, so that pushes
    // repeating it, which venues send whether it changed or not, are not passed on again.
    class FundingChanges final {
    public:
        // Whether `rate` for `funding_time` is news of `symbol`: not what was passed on last.
        // Remembers it as passed on.
        [[nodiscard]]
        bool changed(const std::string_view symbol, const Rate<> rate, const std::chrono::milliseconds funding_time) {
            const auto it = _last.find(symbol);
            if (it != _last.end() && it->second.rate.raw() == rate.raw() && it->second.rate.precision() == rate.precision()
                && it->second.funding_time == funding_time) {
                return false;
            }
            _last.insert_or_assign(std::string(symbol), Last{.rate = rate, .funding_time = funding_time});
            return true;
        }

        // Forgets `symbol`'s, so that its next rate is news, as after it is subscribed to again.
        void forget(const std::string_view symbol) {
            if (const auto it = _last.find(symbol); it != _last.end()) {
                _last.erase(it);
            }
        }

        // Forgets every one, as when a new connection may have missed changes.
        void clear() noexcept {
            _last.clear();
        }

    private:
        struct Last final {
            Rate<> rate;
            std::chrono::milliseconds funding_time;
        };

        StringMap<Last> _last;
    };
}
