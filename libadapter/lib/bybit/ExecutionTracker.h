#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "bybit/msg/Execution.h"
#include "bybit/msg/Order.h"
#include "bybit/msg/Position.h"
#include "domain/Identifier.h"
#include "domain/InstrumentId.h"
#include "instrument/Instruments.h"
#include "order/Order.h"
#include "order/OrderEvents.h"
#include "position/Position.h"
#include "position/PositionSnapshot.h"

namespace scoof::adapter::bybit {
    // What ExecutionTracker has seen, for monitoring: what it could not use is counted, not reported.
    struct ExecutionTrackerStats final {
        std::uint64_t orders = 0;            // order updates
        std::uint64_t executions = 0;
        std::uint64_t positions = 0;         // position updates
        std::uint64_t not_trades = 0;        // executions paying funding or settling, which move nothing here
        std::uint64_t skipped = 0;           // of an instrument not loaded, or that the model cannot hold, see ExecutionSkip
        std::uint64_t refused = 0;           // events an Order or Position refused, as out of turn
        std::uint64_t position_mismatches = 0; // Bybit's positions that differ from those its fills made
    };

    // Keeps the model's orders and positions from Bybit's private topics: "order", which sends
    // each order whole as it changes, "execution", its trades, and "position". Each update
    // gives the events it moved its order through, for the owner to pass on. Runs on one
    // thread; not thread-safe.
    //
    // Orders this program makes are tracked before they are sent; others, placed elsewhere, from
    // their first update. The two topics are separate streams, so their messages cross: an
    // order closed while some of its fills have not come is closed when they do, and fills of an
    // order not yet seen wait, a few hundred at most, for it.
    //
    // Positions are kept from fills, in one-way mode. Seed them from Bybit's positions first,
    // e.g. by REST at start, as fills only move a position from what it was.
    class ExecutionTracker final {
    public:
        // The most fills kept for orders not seen yet; older ones are dropped.
        static constexpr std::size_t MAX_WAITING_FILLS = 256;

        // `instruments` must outlive the tracker.
        explicit ExecutionTracker(const Instruments& instruments);

        // Tracks `order`, made here, to be submitted; false, changing nothing, if an order with
        // its client id is tracked already.
        bool track(Order order);

        // Applies `event`, from elsewhere than Bybit's streams: the answer to a REST request, say.
        std::expected<void, OrderError> apply(const OrderEvent& event);

        // The events `order` moved its order through, applied, in order; nothing for what is
        // not converted.
        std::vector<OrderEvent> on_order(const scoof::bybit::Order& order, std::chrono::milliseconds ts_init);

        // The fill `execution` is, and the close of its order that waited for it, if one did.
        std::vector<OrderEvent> on_execution(const scoof::bybit::Execution& execution, std::chrono::milliseconds ts_init);

        // Bybit's view of a position; seeds the tracker's when it has none.
        std::optional<PositionSnapshot> on_position(const scoof::bybit::Position& position, std::chrono::milliseconds ts_init);

        // Sets the tracker's position to Bybit's, as after fills were missed; false for one that
        // does not fit the instrument.
        bool reset_position(const PositionSnapshot& snapshot);

        [[nodiscard]]
        const Order* order(const ClientOrderId& id) const noexcept;

        [[nodiscard]]
        const Position* position(const InstrumentId& id) const noexcept;

        // Forgets the orders that are closed, with nothing waiting; how many.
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
        struct Tracked final {
            Order order;
            std::optional<OrderEvent> held_close{}; // waits until the order has filled `held_until`
            FixedValue held_until = 0;
        };

        const Instrument* instrument(scoof::bybit::Category category, std::string_view symbol) const;
        // Applies `event` to `tracked`, adding it to `applied`, or counts it refused.
        void apply(Tracked& tracked, const OrderEvent& event, std::vector<OrderEvent>& applied);
        // Applies the fills that waited for `tracked`'s order.
        void apply_waiting(Tracked& tracked, std::vector<OrderEvent>& applied);
        void apply_held(Tracked& tracked, std::vector<OrderEvent>& applied);
        Position& position_of(const InstrumentSpec& spec);

        const Instruments& _instruments;
        std::unordered_map<ClientOrderId, Tracked> _orders;
        std::unordered_map<InstrumentId, Position> _positions;
        std::deque<OrderFilled> _waiting; // fills of orders not seen yet, oldest first
        ExecutionTrackerStats _stats;
    };
}
