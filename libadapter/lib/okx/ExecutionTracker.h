#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <unordered_map>
#include <vector>

#include "common/ExecutionTrackerStats.h"
#include "domain/Currencies.h"
#include "domain/Identifier.h"
#include "domain/InstrumentId.h"
#include "instrument/Instruments.h"
#include "okx/ContractSizes.h"
#include "okx/msg/Order.h"
#include "okx/msg/Position.h"
#include "order/Order.h"
#include "order/OrderEvent.h"
#include "position/Position.h"
#include "position/PositionSnapshot.h"

namespace scoof::adapter::okx {
    // Keeps the model's orders and positions from OKX's private channels: "orders", which sends
    // each order whole as it changes, with the fill that changed it if one did, and
    // "positions". Each push gives the events it moved its order through, for the owner to pass
    // on. Sizes of linear contracts are in the base currency, see ContractSizes. Runs on one
    // thread; not thread-safe.
    //
    // Orders this program makes are tracked before they are sent; others, placed elsewhere, from
    // their first push. As fills come with their order's pushes, in order, nothing waits.
    //
    // Positions are kept from fills, in net mode. Seed them from OKX's positions first, e.g. by
    // REST at start, as fills only move a position from what it was.
    class ExecutionTracker final {
    public:
        // The registries must outlive the tracker.
        ExecutionTracker(const Instruments& instruments, const Currencies& currencies, const ContractSizes& sizes);

        // Tracks `order`, made here, to be submitted; false, changing nothing, if an order with
        // its client id is tracked already.
        bool track(Order order);

        // Applies `event`, from elsewhere than OKX's channels: the answer to a request, say, such
        // as a rejection, which the "orders" channel does not send.
        std::expected<void, OrderError> apply(const OrderEvent& event);

        // The events `order` moved its order through, applied, in order, its fill among them;
        // nothing for what is not converted.
        std::vector<OrderEvent> on_order(const scoof::okx::Order& order, std::chrono::milliseconds ts_init);

        // OKX's view of a position; seeds the tracker's when it has none.
        std::optional<PositionSnapshot> on_position(const scoof::okx::Position& position, std::chrono::milliseconds ts_init);

        // Sets the tracker's position to OKX's, as after fills were missed; false for one that
        // does not fit the instrument.
        bool reset_position(const PositionSnapshot& snapshot);

        [[nodiscard]]
        const Order* order(const ClientOrderId& id) const noexcept;

        [[nodiscard]]
        const Position* position(const InstrumentId& id) const noexcept;

        // Forgets the orders that are closed; how many.
        std::size_t forget_closed();

        [[nodiscard]]
        std::size_t tracked() const noexcept {
            return _orders.size();
        }

        [[nodiscard]]
        const ExecutionTrackerStats& stats() const noexcept {
            return _stats;
        }

    private:
        // Applies `event` to `order`, adding it to `applied`, or counts it refused.
        void apply(Order& order, const OrderEvent& event, std::vector<OrderEvent>& applied);
        Position& position_of(const InstrumentSpec& spec);

        const Instruments& _instruments;
        const Currencies& _currencies;
        const ContractSizes& _sizes;
        std::unordered_map<ClientOrderId, Order> _orders;
        std::unordered_map<InstrumentId, Position> _positions;
        ExecutionTrackerStats _stats;
    };
}
