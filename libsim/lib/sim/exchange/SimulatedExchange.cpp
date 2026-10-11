#include "sim/exchange/Deposit.h"
#include "sim/exchange/SimulatedExchange.h"

#include <algorithm>
#include <format>
#include <utility>
#include <variant>

#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/position/PositionSide.h"
#include "tools/decimal/details/MathUtils.h"

namespace scoof::sim {
    const Currency& settlement_of(const Instrument& instrument) {
        return std::visit([](const auto& kind) -> const Currency& {
            if constexpr (requires { kind.settlement_currency(); }) {
                return kind.settlement_currency();
            } else {
                return kind.quote_currency();
            }
        }, instrument);
    }

    namespace {
        // `ppm` millionths of `price` times `quantity`, at `currency`'s precision, rounded half
        // away from zero; zero if it does not fit.
        Money<> commission(const Price<> price, const Quantity<> quantity, const std::int64_t ppm, const Currency& currency) {
            const Money<> zero(0, currency.precision());
            const auto product = checked_mul(price, quantity);
            // At the finer of the two precisions, so that the fee is rounded once, to the currency's.
            const auto notional = product ? rescale(*product, std::max(product->precision(), currency.precision())) : std::nullopt;
            if (!notional || ppm == 0) {
                return zero;
            }
            const auto raw = details::mul_div_rounded(notional->raw(), details::magnitude(ppm), 1'000'000);
            if (!raw) {
                return zero;
            }
            const auto charged = rescale(Money<>(ppm < 0 ? -*raw : *raw, notional->precision()), currency.precision());
            return charged.value_or(zero);
        }
    }

    SimulatedExchange::SimulatedExchange(const std::string_view venue, const Instruments& instruments, Clock& clock, SimulatedExchangeConfig config):
        ExecutionClient(venue, venue),
        _venue(venue),
        _instruments(instruments),
        _clock(clock),
        _config(std::move(config)) {
        for (const Deposit& deposit: _config.deposits) {
            _account.deposit(deposit.currency, deposit.amount, _clock.now());
        }
    }

    void SimulatedExchange::reset() {
        _in_flight.clear(); // cancels them
        _outbox.clear();
        _matchers.clear();
        _placed.clear();
        _account.clear();
        _stats = {};
        for (const Deposit& deposit: _config.deposits) {
            _account.deposit(deposit.currency, deposit.amount, _clock.now());
        }
    }

    void SimulatedExchange::submit(const Order& order) {
        SubmitCommand command{.order = WorkingOrder{.id = order.client_order_id(),
                                                    .side = order.side(),
                                                    .type = order.type(),
                                                    .leaves = order.leaves_quantity(),
                                                    .price = order.price(),
                                                    .trigger_price = order.trigger_price(),
                                                    .time_in_force = order.time_in_force(),
                                                    .post_only = order.post_only()},
                              .instrument = order.instrument_id(),
                              .reduce_only = order.reduce_only()};
        send([this, command = std::move(command)]() mutable { act_submit(std::move(command)); });
    }

    void SimulatedExchange::modify(const Order& order, const ModifyOrder& command) {
        send([this, instrument = order.instrument_id(), command] { act_modify(instrument, command); });
    }

    void SimulatedExchange::cancel(const Order& order) {
        send([this, instrument = order.instrument_id(), id = order.client_order_id()] { act_cancel(instrument, id); });
    }

    void SimulatedExchange::process(const QuoteTick& quote) {
        OrderMatcher* matcher = quote.instrument_id().venue() == _venue ? matcher_for(quote.instrument_id()) : nullptr;
        if (matcher == nullptr) {
            return;
        }
        std::vector<MatchEvent> events;
        matcher->on_quote(quote, events);
        record(events);
        flush();
    }

    void SimulatedExchange::process(const TradeTick& trade) {
        OrderMatcher* matcher = trade.instrument_id().venue() == _venue ? matcher_for(trade.instrument_id()) : nullptr;
        if (matcher == nullptr) {
            return;
        }
        std::vector<MatchEvent> events;
        matcher->on_trade(trade, events);
        record(events);
        flush();
    }

    void SimulatedExchange::process(const OrderBookDeltas& deltas) {
        if (OrderMatcher* matcher = deltas.instrument_id().venue() == _venue ? matcher_for(deltas.instrument_id()) : nullptr) {
            matcher->on_book(deltas);
        }
    }

    std::optional<Price<>> SimulatedExchange::mark(const Position& position) const {
        const OrderMatcher* market = matcher(position.instrument_id());
        if (market == nullptr) {
            return std::nullopt;
        }
        const auto quoted = position.side() == PositionSide::Short ? market->ask() : market->bid();
        return quoted ? quoted : market->last();
    }

    std::optional<Money<>> SimulatedExchange::equity(const std::string_view currency) const {
        return _account.equity(currency, [this](const Position& position) { return mark(position); });
    }

    const OrderMatcher* SimulatedExchange::matcher(const InstrumentId& instrument) const {
        const auto it = _matchers.find(instrument);
        return it == _matchers.end() ? nullptr : &it->second;
    }

    void SimulatedExchange::send(std::move_only_function<void()> act) {
        if (_config.latency.count() <= 0) {
            act();
            return;
        }
        const std::uint64_t id = _next_command++;
        _in_flight.emplace(id, _clock.at(_clock.now() + _config.latency, [this, id, act = std::move(act)]() mutable {
            auto run = std::move(act);
            _in_flight.erase(id); // fired: nothing to cancel
            run();
        }));
    }

    void SimulatedExchange::act_submit(SubmitCommand command) {
        ++_stats.orders;
        const auto now = _clock.now();
        const ClientOrderId id = command.order.id;
        const auto reject = [&](std::string reason) {
            ++_stats.rejected;
            _outbox.emplace_back(OrderRejected{.client_order_id = id, .reason = std::move(reason), .ts_event = now, .ts_init = now});
            flush();
        };

        OrderMatcher* matcher = matcher_for(command.instrument);
        if (matcher == nullptr) {
            return reject("unknown instrument");
        }
        if (_placed.contains(id)) {
            return reject("an order of that client id is working");
        }
        if (command.reduce_only && !reduces(command.instrument, command.order.side, command.order.leaves)) {
            return reject("a reduce-only order would not reduce the position");
        }
        const OrderSide side = command.order.side;
        const Quantity<> quantity = command.order.leaves;
        std::vector<MatchEvent> events;
        if (const auto added = matcher->add(std::move(command.order), events); !added) {
            return reject(std::string(to_string(added.error())));
        }

        const auto venue_order_id = *VenueOrderId::from(std::format("SIM-{}", ++_next_venue_id));
        _placed.emplace(id, Placed{.instrument = command.instrument,
                                   .venue_order_id = venue_order_id,
                                   .side = side,
                                   .quantity = quantity,
                                   .filled = Quantity<>(0, quantity.precision())});
        _outbox.emplace_back(OrderAccepted{.client_order_id = id, .venue_order_id = venue_order_id, .ts_event = now, .ts_init = now});
        record(events);
        flush();
    }

    void SimulatedExchange::act_modify(const InstrumentId& instrument, const ModifyOrder& command) {
        const auto now = _clock.now();
        const auto it = _placed.find(command.client_order_id);
        OrderMatcher* matcher = matcher_for(instrument);
        if (it == _placed.end() || matcher == nullptr) {
            ++_stats.modifies_refused; // done with meanwhile
            return;
        }
        const InstrumentSpec& spec = matcher->spec();

        std::optional<Quantity<>> quantity;
        std::optional<Quantity<>> leaves;
        if (command.quantity) {
            quantity = spec.make_quantity(*command.quantity);
            leaves = quantity ? checked_sub(*quantity, it->second.filled) : std::nullopt;
            if (!leaves || leaves->raw() == 0) {
                ++_stats.modifies_refused; // not above what filled
                return;
            }
        }
        const auto price = command.price ? spec.make_price(*command.price) : std::nullopt;
        const auto trigger_price = command.trigger_price ? spec.make_price(*command.trigger_price) : std::nullopt;
        if (price.has_value() != command.price.has_value() || trigger_price.has_value() != command.trigger_price.has_value()) {
            ++_stats.modifies_refused;
            return;
        }

        std::vector<MatchEvent> events;
        if (!matcher->modify(command.client_order_id, leaves, price, trigger_price, events)) {
            ++_stats.modifies_refused;
            return;
        }
        if (quantity) {
            it->second.quantity = *quantity;
        }
        _outbox.emplace_back(OrderUpdated{.client_order_id = command.client_order_id,
                                          .quantity = it->second.quantity,
                                          .price = price,
                                          .trigger_price = trigger_price,
                                          .ts_event = now,
                                          .ts_init = now});
        record(events);
        flush();
    }

    void SimulatedExchange::act_cancel(const InstrumentId& instrument, const ClientOrderId& id) {
        OrderMatcher* matcher = matcher_for(instrument);
        if (matcher == nullptr || !matcher->cancel(id)) {
            ++_stats.cancels_too_late; // filled or canceled meanwhile
            return;
        }
        _placed.erase(id);
        const auto now = _clock.now();
        _outbox.emplace_back(OrderCanceled{.client_order_id = id, .ts_event = now, .ts_init = now});
        flush();
    }

    OrderMatcher* SimulatedExchange::matcher_for(const InstrumentId& instrument) {
        if (const auto it = _matchers.find(instrument); it != _matchers.end()) {
            return &it->second;
        }
        const Instrument* found = _instruments.find(instrument);
        if (found == nullptr || instrument.venue() != _venue) {
            return nullptr;
        }
        return &_matchers.emplace(instrument, OrderMatcher(spec_of(*found), _config.matching)).first->second;
    }

    bool SimulatedExchange::reduces(const InstrumentId& instrument, const OrderSide side, const Quantity<> quantity) const {
        const Position* position = _account.position(instrument);
        return position != nullptr && position->reduced_by(side) && details::at_most(quantity, position->quantity());
    }

    const Fees& SimulatedExchange::fees_of(const InstrumentId& instrument) const {
        const auto it = _config.instrument_fees.find(instrument);
        return it == _config.instrument_fees.end() ? _config.fees : it->second;
    }

    void SimulatedExchange::record(const std::vector<MatchEvent>& events) {
        const auto now = _clock.now();
        for (const MatchEvent& event: events) {
            if (const auto* fill = std::get_if<MatchFill>(&event)) {
                record_fill(*fill);
            } else if (const auto* trigger = std::get_if<MatchTrigger>(&event)) {
                _outbox.emplace_back(OrderTriggered{.client_order_id = trigger->id, .ts_event = now, .ts_init = now});
            } else if (const auto* cancel = std::get_if<MatchCancel>(&event)) {
                _placed.erase(cancel->id);
                _outbox.emplace_back(OrderCanceled{.client_order_id = cancel->id, .ts_event = now, .ts_init = now});
            }
        }
    }

    void SimulatedExchange::record_fill(const MatchFill& match) {
        const auto it = _placed.find(match.id);
        if (it == _placed.end()) {
            return;
        }
        Placed& placed = it->second;
        const Instrument* instrument = _instruments.find(placed.instrument);
        if (instrument == nullptr) {
            return;
        }
        const Currency& settlement = settlement_of(*instrument);
        const Fees& fees = fees_of(placed.instrument);
        const std::int64_t ppm = match.liquidity == LiquiditySide::Maker ? fees.maker_ppm : fees.taker_ppm;
        const auto now = _clock.now();
        const OrderFilled fill{.client_order_id = match.id,
                               .venue_order_id = placed.venue_order_id,
                               .instrument_id = placed.instrument,
                               .trade_id = *TradeId::from(std::format("SIM-T{}", ++_next_trade_id)),
                               .side = placed.side,
                               .last_quantity = match.quantity,
                               .last_price = match.price,
                               .liquidity_side = match.liquidity,
                               .commission = commission(match.price, match.quantity, ppm, settlement),
                               .commission_currency = settlement,
                               .ts_event = now,
                               .ts_init = now};
        if (!_account.apply(spec_of(*instrument), settlement, fill)) {
            // Too large for the position or the balance to hold: told as a fill, the engine
            // would have what the account has not. The venue takes the order off instead.
            ++_stats.fills_refused;
            const InstrumentId traded = placed.instrument;
            _placed.erase(it);
            if (OrderMatcher* matcher = matcher_for(traded)) {
                static_cast<void>(matcher->cancel(match.id)); // gone already, if it was all of it
            }
            _outbox.emplace_back(OrderCanceled{.client_order_id = match.id, .ts_event = now, .ts_init = now});
            return;
        }
        ++_stats.fills;
        placed.filled = placed.filled + match.quantity;
        if (placed.filled >= placed.quantity) {
            _placed.erase(it);
        }
        _outbox.emplace_back(fill);
    }

    void SimulatedExchange::flush() {
        if (_flushing) {
            return;
        }
        _flushing = true;
        while (!_outbox.empty()) {
            const OrderEvent event = std::move(_outbox.front());
            _outbox.pop_front();
            static_cast<void>(handle_event(event));
        }
        _flushing = false;
    }
}
