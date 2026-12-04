#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <unordered_map>
#include <vector>

#include "adapter/common/details/ExecutionSkip.h"
#include "adapter/common/details/InstrumentConversion.h"
#include "adapter/common/execution/ExecutionTrackerStats.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instruments.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "model/position/PositionSnapshot.h"

namespace scoof::adapter {
    // What every venue's ExecutionTracker keeps: the model's orders, by client id, and its
    // positions, by instrument, from the venue's private streams. The venue's tracker reads its
    // updates into these, with the helpers below. Runs on one thread; not thread-safe.
    //
    // Orders this program makes are tracked before they are sent; others, placed elsewhere, from
    // their first update. Positions are kept from fills, net. Seed them from the venue's
    // positions first, e.g. by REST at start, as fills only move a position from what it was.
    class ExecutionTrackerBase {
    public:
        // Tracks `order`, made here, to be submitted; false, changing nothing, if an order with
        // its client id is tracked already.
        [[nodiscard]]
        bool track(Order order);

        // Applies `event`, from elsewhere than the venue's streams: the answer to a request, say.
        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderEvent& event);

        // Sets the tracker's position to the venue's, as after fills were missed; false for one
        // that does not fit the instrument.
        [[nodiscard]]
        bool reset_position(const PositionSnapshot& snapshot);

        [[nodiscard]]
        const Order* order(const ClientOrderId& id) const noexcept;

        [[nodiscard]]
        const Position* position(const InstrumentId& id) const noexcept;

        // The orders tracked that are open, those whose close waits for fills among them, in no
        // particular order.
        [[nodiscard]]
        std::vector<const Order*> open_orders() const;

        // Forgets the orders that are closed, with nothing waiting; how many.
        [[nodiscard]]
        std::size_t forget_closed();

        [[nodiscard]]
        std::size_t tracked() const noexcept {
            return _orders.size();
        }

        [[nodiscard]]
        const ExecutionTrackerStats& stats() const noexcept {
            return _stats;
        }

    protected:
        // An order tracked, with the close that waits for its last fills, if one does: a venue
        // whose fills come on a stream of their own may report an order closed before them.
        struct Tracked final {
            Order order;
            std::optional<OrderEvent> held_close{}; // waits until the order has filled `held_until`
            FixedValue held_until = 0;
        };

        // `instruments` must outlive the tracker.
        explicit ExecutionTrackerBase(const Instruments& instruments);
        ~ExecutionTrackerBase() = default;

        ExecutionTrackerBase(const ExecutionTrackerBase&) = delete;
        ExecutionTrackerBase& operator=(const ExecutionTrackerBase&) = delete;

        // The instrument of `id`, if it is loaded.
        [[nodiscard]]
        const Instrument* instrument(const std::optional<InstrumentId>& id) const;

        // The order of `id`, if it is tracked.
        [[nodiscard]]
        Tracked* find(const ClientOrderId& id);

        // The order of `id`, tracked from now if it is not yet: one placed elsewhere, made of
        // `params` when the venue says it was `created`. Null, counting it skipped, if it is not
        // tracked and `params` makes no order.
        [[nodiscard]]
        Tracked* find_or_adopt(const ClientOrderId& id, const InstrumentSpec& spec, const std::expected<OrderParams, details::ExecutionSkip>& params,
                               std::chrono::milliseconds created);

        // Applies `event` to `tracked`'s order, adding it to `applied`, or counts it refused.
        void apply(Tracked& tracked, const OrderEvent& event, std::vector<OrderEvent>& applied);

        // The venue has `tracked`'s order, so it was sent: submitted, if it was not yet.
        void submitted(Tracked& tracked, VenueTime ts_venue, LocalTime ts_local, std::vector<OrderEvent>& applied);

        // The venue has `tracked`'s order as `venue_id`, so it was sent, and accepted: submitted
        // and accepted, if it was not yet; for a venue whose pushes of orders bring no rejections.
        void acknowledged(Tracked& tracked, const VenueOrderId& venue_id, VenueTime ts_venue, LocalTime ts_local, std::vector<OrderEvent>& applied);

        // Applies the order's new size, price and trigger price, those that changed, if it is
        // open: what the venue sends of an amended order. A size no greater than what has filled
        // is not one the order can take.
        void amend(Tracked& tracked, const std::optional<Quantity>& size, const std::optional<Price>& price, const std::optional<Price>& trigger,
                   VenueTime ts_venue, LocalTime ts_local, std::vector<OrderEvent>& applied);

        // Closes `tracked`'s open order with `close`: once it has filled `filled`, the size the
        // venue says it filled, if fills are yet to come; else at once.
        void close(Tracked& tracked, const OrderEvent& close, const std::optional<Quantity>& filled, std::vector<OrderEvent>& applied);

        // Applies the close held for `tracked`, if its fills have come.
        void apply_held(Tracked& tracked, std::vector<OrderEvent>& applied);

        // Applies `fill` to `tracked`'s order, if it is tracked, and to the position: the
        // order's answer. A fill the order has had already is a repeat, which the position would
        // count twice, so is not applied to it; other refusals are counted.
        [[nodiscard]]
        std::expected<void, OrderError> fill(Tracked* tracked, const InstrumentSpec& spec, const OrderFilled& fill);

        // Applies `fill` as fill() does, adding it to `applied` whenever the position took it,
        // the order too or not: the engine's position takes every fill it is handed that is not
        // one its order has had, as the tracker's does, so that a fill handed on only when the
        // order took it would leave the engine's position short of the venue's. False for a
        // fill the order has had already, which nothing took.
        [[nodiscard]]
        bool record_fill(Tracked* tracked, const InstrumentSpec& spec, const OrderFilled& fill, std::vector<OrderEvent>& applied);

        // Applies `payment` to the position of its instrument, which keeps it apart from its
        // profit; false, counting it skipped, for a position not kept here, or refused.
        [[nodiscard]]
        bool apply_funding(const FundingPayment& payment);

        // The venue's view of a position of `instrument`, made of it by `convert`:
        // seeds the tracker's when it has none, and is checked against it when it has.
        template<typename Convert>
        [[nodiscard]]
        std::optional<PositionSnapshot> position_update(const Instrument* instrument, Convert&& convert) {
            ++_stats.positions;
            if (instrument == nullptr) {
                ++_stats.skipped;
                return std::nullopt;
            }
            const std::expected<PositionSnapshot, details::ExecutionSkip> snapshot = convert(*instrument);
            if (!snapshot) {
                ++_stats.skipped;
                return std::nullopt;
            }
            return observe(*snapshot);
        }

        // Funding the venue charged or paid a position of `instrument`, made of it by `convert`
        // (a std::optional or std::expected), applied to the position. Nothing, counting it
        // skipped, for an instrument not loaded, funding `convert` makes nothing of, or that the
        // position does not take.
        template<typename Convert>
        [[nodiscard]]
        std::optional<FundingPayment> funding_update(const Instrument* instrument, Convert&& convert) {
            if (instrument == nullptr) {
                ++_stats.skipped;
                return std::nullopt;
            }
            const auto payment = convert(*instrument);
            if (!payment) {
                ++_stats.skipped;
                return std::nullopt;
            }
            if (!apply_funding(*payment)) {
                return std::nullopt;
            }
            return *payment;
        }

        ExecutionTrackerStats _stats;

    private:
        [[nodiscard]]
        std::optional<PositionSnapshot> observe(const PositionSnapshot& snapshot);

        const Instruments& _instruments;
        std::unordered_map<ClientOrderId, Tracked> _orders;
        std::unordered_map<InstrumentId, Position> _positions;
    };
}
