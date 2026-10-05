#include "ExecutionTracker.h"

#include <utility>

#include "okx/Symbology.h"
#include "okx/details/ExecutionConverter.h"

namespace scoof::adapter::okx {
    ExecutionTracker::ExecutionTracker(const Instruments& instruments, const Currencies& currencies, const ContractSizes& sizes):
        _instruments(instruments),
        _currencies(currencies),
        _sizes(sizes) {}

    bool ExecutionTracker::track(Order order) {
        const ClientOrderId id = order.client_order_id();
        return _orders.try_emplace(id, std::move(order)).second;
    }

    std::expected<void, OrderError> ExecutionTracker::apply(const OrderEvent& event) {
        const ClientOrderId& id = std::visit([](const auto& concrete) -> const ClientOrderId& { return concrete.client_order_id; }, event);
        const auto it = _orders.find(id);
        if (it == _orders.end()) {
            return std::unexpected(OrderError::WrongOrder);
        }
        return it->second.apply(event);
    }

    void ExecutionTracker::apply(Order& order, const OrderEvent& event, std::vector<OrderEvent>& applied) {
        if (order.apply(event)) {
            applied.push_back(event);
        } else {
            ++_stats.refused;
        }
    }

    std::vector<OrderEvent> ExecutionTracker::on_order(const api::Order& update, const std::chrono::milliseconds ts_init) {
        ++_stats.orders;
        std::vector<OrderEvent> applied;
        const auto instrument_key = instrument_id(update.inst_id);
        const Instrument* instrument = instrument_key ? _instruments.find(*instrument_key) : nullptr;
        const auto id = details::client_order_id(update);
        const auto venue_id = VenueOrderId::from(update.ord_id);
        if (instrument == nullptr || !id || !venue_id) {
            ++_stats.skipped;
            return applied;
        }
        const InstrumentSpec& spec = spec_of(*instrument);
        const auto ts = update.updated_time;

        auto it = _orders.find(*id);
        if (it == _orders.end()) {
            // Placed elsewhere: tracked from here, as made when OKX says it was.
            auto params = details::to_order_params(spec, _sizes, update);
            auto made = params ? Order::from(spec, *params, update.created_time) : std::nullopt;
            if (!made) {
                ++_stats.skipped;
                return applied;
            }
            it = _orders.emplace(*id, std::move(*made)).first;
        }
        Order& order = it->second;

        // OKX has it, so it was sent, and accepted: "orders" sends no rejections.
        if (order.status() == OrderStatus::Initialized) {
            apply(order, OrderSubmitted{.client_order_id = *id, .ts_event = ts, .ts_init = ts_init}, applied);
        }
        if (!order.venue_order_id()) {
            apply(order, OrderAccepted{.client_order_id = *id, .venue_order_id = *venue_id, .ts_event = ts, .ts_init = ts_init}, applied);
        }

        if (order.is_open()) {
            // Amended. OKX sizes a spot market buy in the quote currency, so its size says nothing here.
            const auto size = details::sized_in_quote(update) ? std::nullopt : _sizes.quantity(spec, update.inst_id, update.size);
            const auto price = has_price(order.type()) && update.price ? spec.make_price(Price<>(update.price->raw(), update.price->precision())) : std::nullopt;
            const bool resized = size && *size != order.quantity() && size->raw() > order.filled_quantity().raw();
            const bool repriced = price && price != order.price();
            if (resized || repriced) {
                apply(order, OrderUpdated{.client_order_id = *id, .quantity = resized ? *size : order.quantity(), .price = repriced ? price : std::nullopt,
                                          .ts_event = ts, .ts_init = ts_init},
                      applied);
            }
        }

        if (auto fill = details::to_fill(*instrument, _sizes, _currencies, update, ts_init)) {
            ++_stats.executions;
            // The order tells a repeat apart; the position would count it twice.
            if (const auto result = order.apply(*fill); !result) {
                ++_stats.refused;
                if (result.error() == OrderError::DuplicateFill) {
                    return applied;
                }
            } else {
                applied.push_back(*fill);
            }
            if (!position_of(spec).apply(*fill)) {
                ++_stats.refused;
            }
        } else if (fill.error() != details::ExecutionSkip::no_fill) {
            ++_stats.skipped;
        }

        const bool canceled = update.state == api::OrderState::Canceled || update.state == api::OrderState::MmpCanceled;
        if (canceled && order.is_open()) {
            apply(order, OrderCanceled{.client_order_id = *id, .ts_event = ts, .ts_init = ts_init}, applied);
        }
        return applied;
    }

    std::optional<PositionSnapshot> ExecutionTracker::on_position(const api::Position& update, const std::chrono::milliseconds ts_init) {
        ++_stats.positions;
        const auto key = instrument_id(update.inst_id);
        const Instrument* instrument = key ? _instruments.find(*key) : nullptr;
        if (instrument == nullptr) {
            ++_stats.skipped;
            return std::nullopt;
        }
        auto snapshot = details::to_position_snapshot(spec_of(*instrument), _sizes, update, ts_init);
        if (!snapshot) {
            ++_stats.skipped;
            return std::nullopt;
        }
        const auto kept = _positions.find(snapshot->instrument_id);
        if (kept == _positions.end()) {
            if (!reset_position(*snapshot)) {
                ++_stats.skipped;
            }
        } else if (!kept->second.matches(*snapshot)) {
            ++_stats.position_mismatches;
        }
        return *snapshot;
    }

    bool ExecutionTracker::reset_position(const PositionSnapshot& snapshot) {
        const Instrument* instrument = _instruments.find(snapshot.instrument_id);
        auto position = instrument ? Position::from(spec_of(*instrument), snapshot) : std::nullopt;
        if (!position) {
            return false;
        }
        _positions.insert_or_assign(snapshot.instrument_id, std::move(*position));
        return true;
    }

    Position& ExecutionTracker::position_of(const InstrumentSpec& spec) {
        return _positions.try_emplace(spec.id(), spec).first->second;
    }

    const Order* ExecutionTracker::order(const ClientOrderId& id) const noexcept {
        const auto it = _orders.find(id);
        return it != _orders.end() ? &it->second : nullptr;
    }

    const Position* ExecutionTracker::position(const InstrumentId& id) const noexcept {
        const auto it = _positions.find(id);
        return it != _positions.end() ? &it->second : nullptr;
    }

    std::size_t ExecutionTracker::forget_closed() {
        return std::erase_if(_orders, [](const auto& entry) { return entry.second.is_closed(); });
    }
}
