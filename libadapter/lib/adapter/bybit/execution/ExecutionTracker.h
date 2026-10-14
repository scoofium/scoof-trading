#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <vector>

#include "adapter/common/execution/ExecutionTrackerBase.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instruments.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"
#include "protocol/bybit/msg/Execution.h"
#include "protocol/bybit/msg/Order.h"
#include "protocol/bybit/msg/Position.h"

namespace scoof::adapter::bybit {
    // Keeps the model's orders and positions from Bybit's private topics: "order", which sends
    // each order whole as it changes, "execution", its trades and the funding its positions
    // paid or were paid, and "position". Each update
    // gives the events it moved its order through, for the owner to pass on. Runs on one
    // thread; not thread-safe.
    //
    // The two topics are separate streams, so their messages cross: an order closed while some
    // of its fills have not come is closed when they do, and fills of an order not yet seen
    // wait, a few hundred at most, for it. Positions are kept in one-way mode.
    class ExecutionTracker final: public ExecutionTrackerBase {
    public:
        // The most fills kept for orders not seen yet; older ones are dropped.
        static constexpr std::size_t MAX_WAITING_FILLS = 256;

        // `instruments` must outlive the tracker.
        explicit ExecutionTracker(const Instruments& instruments);

        // The client id the tracker knows `order` by: its orderLinkId, or, for an order without
        // one, its orderId. None for an order with neither.
        [[nodiscard]]
        static std::optional<ClientOrderId> client_order_id(const scoof::bybit::Order& order);

        // The events `order` moved its order through, applied, in order; nothing for what is
        // not converted.
        std::vector<OrderEvent> on_order(const scoof::bybit::Order& order, std::chrono::milliseconds ts_init);

        // The fill `execution` is, and the close of its order that waited for it, if one did.
        std::vector<OrderEvent> on_execution(const scoof::bybit::Execution& execution, std::chrono::milliseconds ts_init);

        // Whether `execution` is funding, for on_funding(), rather than for on_execution().
        [[nodiscard]]
        static bool is_funding(const scoof::bybit::Execution& execution) noexcept;

        // The funding `execution` paid or charged a position, applied to the tracker's position;
        // nothing for one not converted, or of a position not kept here.
        std::optional<FundingPayment> on_funding(const scoof::bybit::Execution& execution, std::chrono::milliseconds ts_init);

        // Bybit's view of a position; seeds the tracker's when it has none.
        std::optional<PositionSnapshot> on_position(const scoof::bybit::Position& position, std::chrono::milliseconds ts_init);

    private:
        // Applies the fills that waited for `tracked`'s order.
        void apply_waiting(Tracked& tracked, std::vector<OrderEvent>& applied);

        std::deque<OrderFilled> _waiting; // fills of orders not seen yet, oldest first
    };
}
