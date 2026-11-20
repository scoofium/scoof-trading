#pragma once

#include <chrono>
#include <optional>

#include "adapter/bybit/protocol/msg/Ticker.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::adapter::bybit::details {
    // What a symbol's ticker ("tickers.") says of its funding. Bybit pushes a snapshot, then
    // deltas of only the fields that changed, a few times a second, the mark price among them:
    // they are merged here, so that each push gives the whole of it.
    class FundingTicker final {
    public:
        // Applies a push of the ticker.
        void apply(const scoof::bybit::Ticker& ticker) {
            if (ticker.type == scoof::bybit::UpdateType::Snapshot) {
                *this = {};
            }
            if (ticker.funding_rate) {
                _rate = ticker.funding_rate;
            }
            if (ticker.next_funding_time) {
                _funding_time = ticker.next_funding_time;
            }
            if (ticker.mark_price) {
                _mark_price = ticker.mark_price;
            }
        }

        // Nothing until a push has given it; never, for a contract without funding, such as a
        // dated future, whose ticker leaves it empty.
        [[nodiscard]]
        const std::optional<protocol::Decimal>& rate() const noexcept {
            return _rate;
        }

        // When the rate is charged; nothing until a push has given it, or when Bybit gives 0.
        [[nodiscard]]
        std::optional<std::chrono::milliseconds> funding_time() const noexcept {
            return _funding_time && _funding_time->count() > 0 ? _funding_time : std::nullopt;
        }

        [[nodiscard]]
        const std::optional<protocol::Decimal>& mark_price() const noexcept {
            return _mark_price;
        }

    private:
        std::optional<protocol::Decimal> _rate;
        std::optional<std::chrono::milliseconds> _funding_time;
        std::optional<protocol::Decimal> _mark_price;
    };
}
