#include "sim/exchange/Deposit.h"
#include "sim/exchange/SimulatedExchange.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>
#include <variant>

#include "model/funding/FundingPayment.h"
#include "model/account/AccountBalance.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/position/ClosingPrice.h"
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
        // A simulated venue's clock is the backtest's: what it stamps is that time.
        [[nodiscard]]
        VenueTime venue_time(const LocalTime now) noexcept {
            return now.since_epoch();
        }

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

        // `ppm` millionths of `quantity` of the base currency a pair's buy receives, at
        // `currency`'s precision, rounded half away from zero; zero if it does not fit.
        Money<> commission(const Quantity<> quantity, const std::int64_t ppm, const Currency& currency) {
            const Money<> zero(0, currency.precision());
            const auto amount = rescale(Money<>(static_cast<SignedFixedValue>(quantity.raw()), quantity.precision()),
                                        std::max(quantity.precision(), currency.precision()));
            if (!amount || ppm == 0) {
                return zero;
            }
            const auto raw = details::mul_div_rounded(amount->raw(), details::magnitude(ppm), 1'000'000);
            const auto charged = raw ? rescale(Money<>(ppm < 0 ? -*raw : *raw, amount->precision()), currency.precision()) : std::nullopt;
            return charged.value_or(zero);
        }

        // What `position` receives of funding at `rate` with the price at `mark`, at `currency`'s
        // precision, rounded half away from zero, once: below zero when it pays. Nothing if it
        // does not fit.
        std::optional<Money<>> funding_due(const Position& position, const Rate<> rate, const Price<> mark, const Currency& currency) {
            const auto product = checked_mul(mark, position.quantity());
            if (!product) {
                return std::nullopt;
            }
            // The value times the rate is at the sum of their precisions. Coarser than the
            // currency's, the value is made finer first, exactly; then the product is divided
            // down to the currency's precision, which is the one rounding.
            const int exact = product->precision() + rate.precision();
            const int lift = std::max(0, currency.precision() - exact);
            const auto value = rescale(*product, static_cast<FixedPrecision>(product->precision() + lift));
            const auto down = static_cast<std::size_t>(exact + lift - currency.precision());
            if (!value || down >= std::size(details::POW10_U64)) {
                return std::nullopt;
            }
            const auto raw = details::mul_div_rounded(value->raw(), details::magnitude(rate.raw()), details::POW10_U64[down]);
            if (!raw) {
                return std::nullopt;
            }
            // Longs pay when the rate is above zero, shorts when it is below.
            const bool pays = (position.side() == PositionSide::Long) == (rate.raw() > 0);
            return Money<>(pays ? -*raw : *raw, currency.precision());
        }

        // Halfway between `bid` and `ask`, exactly, at one more digit; nothing out of range.
        std::optional<Price<>> midpoint(const Price<> bid, const Price<> ask) {
            const auto sum = bid.precision() == ask.precision() && bid.precision() + 1 < DYNAMIC_PRECISION ? checked_add(bid, ask) : std::nullopt;
            const auto mid = sum ? checked_mul(*sum, 5) : std::nullopt;
            return mid ? std::optional(Price<>(mid->raw(), static_cast<FixedPrecision>(bid.precision() + 1))) : std::nullopt;
        }
    }

    SimulatedExchange::SimulatedExchange(const std::string_view venue, const Instruments& instruments, Clock& clock, SimulatedExchangeConfig config):
        ExecutionClient(venue, venue),
        _venue(venue),
        _instruments(instruments),
        _clock(clock),
        _config(std::move(config)) {
        for (const Deposit& deposit: _config.deposits) {
            _account.deposit(deposit.currency, deposit.amount, _clock.now().since_epoch());
        }
    }

    void SimulatedExchange::start() {
        for (const Instrument& instrument: _instruments.all()) {
            if (std::holds_alternative<CurrencyPair>(instrument) && spec_of(instrument).id().venue() == _venue) {
                _trades_pairs = true;
            }
        }
        _balances_changed = true;
        flush();
    }

    void SimulatedExchange::reset() {
        _in_flight.clear(); // cancels them
        _outbox.clear();
        _matchers.clear();
        _placed.clear();
        _funding.clear(); // cancels their timers
        _funded_until.clear();
        _last_funding.reset();
        _account.clear();
        _stats = {};
        _balances_changed = true;
        for (const Deposit& deposit: _config.deposits) {
            _account.deposit(deposit.currency, deposit.amount, _clock.now().since_epoch());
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

    void SimulatedExchange::process(const FundingRate& funding) {
        const InstrumentId& instrument = funding.instrument_id();
        if (instrument.venue() != _venue || _instruments.find(instrument) == nullptr) {
            return;
        }
        if (const auto funded = _funded_until.find(instrument); funded != _funded_until.end() && funding.funding_time() <= funded->second) {
            return; // charged already
        }
        if (funding.is_settled()) {
            _funding.erase(instrument); // the forecast, if its time is this one's
            charge(funding);
            return;
        }
        // A forecast: the last before the time is charged at it. One for a later time replaces
        // one for an earlier, whose time a settled rate charges, if it comes.
        _funding.insert_or_assign(instrument, PendingFunding{
            .rate = funding,
            .timer = _clock.at(funding.funding_time().since_epoch(), [this, instrument] { // the backtest's clock is the venue's
                const auto it = _funding.find(instrument);
                if (it == _funding.end()) {
                    return;
                }
                const FundingRate due = it->second.rate;
                _funding.erase(it); // fired: nothing to cancel
                charge(due);
            }),
        });
    }

    std::optional<Price<>> SimulatedExchange::mark(const Position& position) const {
        const OrderMatcher* market = matcher(position.instrument_id());
        if (market == nullptr) {
            return std::nullopt;
        }
        const auto quoted = closing_price(position.side(), market->bid(), market->ask());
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
            _outbox.emplace_back(OrderRejected{.client_order_id = id, .reason = std::move(reason), .ts_venue = venue_time(now), .ts_local = now});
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
        const Instrument* instrument = _instruments.find(command.instrument);
        if (const auto* pair = instrument ? std::get_if<CurrencyPair>(instrument) : nullptr; pair != nullptr && !covered(*pair, command)) {
            return reject("insufficient balance");
        }
        const OrderSide side = command.order.side;
        const Quantity<> quantity = command.order.leaves;
        const auto locks_at = command.order.price ? command.order.price : command.order.trigger_price;
        std::vector<MatchEvent> events;
        if (const auto added = matcher->add(std::move(command.order), events); !added) {
            return reject(std::string(to_string(added.error())));
        }

        const auto venue_order_id = *VenueOrderId::from(std::format("SIM-{}", ++_next_venue_id));
        _placed.emplace(id, Placed{.instrument = command.instrument,
                                   .venue_order_id = venue_order_id,
                                   .side = side,
                                   .quantity = quantity,
                                   .filled = Quantity<>(0, quantity.precision()),
                                   .price = locks_at});
        _balances_changed = true;
        _outbox.emplace_back(OrderAccepted{.client_order_id = id, .venue_order_id = venue_order_id, .ts_venue = venue_time(now), .ts_local = now});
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
        if (price || trigger_price) {
            it->second.price = price ? price : trigger_price;
        }
        _balances_changed = true;
        _outbox.emplace_back(OrderUpdated{.client_order_id = command.client_order_id,
                                          .quantity = it->second.quantity,
                                          .price = price,
                                          .trigger_price = trigger_price,
                                          .ts_venue = venue_time(now),
                                          .ts_local = now});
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
        _balances_changed = true;
        const auto now = _clock.now();
        _outbox.emplace_back(OrderCanceled{.client_order_id = id, .ts_venue = venue_time(now), .ts_local = now});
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
        _trades_pairs = _trades_pairs || std::holds_alternative<CurrencyPair>(*found);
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
                _outbox.emplace_back(OrderTriggered{.client_order_id = trigger->id, .ts_venue = venue_time(now), .ts_local = now});
            } else if (const auto* cancel = std::get_if<MatchCancel>(&event)) {
                _placed.erase(cancel->id);
                _balances_changed = true;
                _outbox.emplace_back(OrderCanceled{.client_order_id = cancel->id, .ts_venue = venue_time(now), .ts_local = now});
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
        // A pair's buy pays in the base currency it receives; all else, in the settlement currency.
        const auto* pair = std::get_if<CurrencyPair>(instrument);
        const bool in_base = pair != nullptr && placed.side == OrderSide::Buy;
        const Currency& charged_in = in_base ? pair->base_currency() : settlement;
        const auto now = _clock.now();
        const OrderFilled fill{.client_order_id = match.id,
                               .venue_order_id = placed.venue_order_id,
                               .instrument_id = placed.instrument,
                               .trade_id = *TradeId::from(std::format("SIM-T{}", ++_next_trade_id)),
                               .side = placed.side,
                               .last_quantity = match.quantity,
                               .last_price = match.price,
                               .liquidity_side = match.liquidity,
                               .commission = in_base ? commission(match.quantity, ppm, charged_in) : commission(match.price, match.quantity, ppm, charged_in),
                               .commission_currency = charged_in,
                               .ts_venue = venue_time(now),
                               .ts_local = now};
        _balances_changed = true;
        if (!_account.apply(*instrument, settlement, fill)) {
            // Too large for the position or the balance to hold: told as a fill, the engine
            // would have what the account has not. The venue takes the order off instead.
            ++_stats.fills_refused;
            const InstrumentId traded = placed.instrument;
            _placed.erase(it);
            if (OrderMatcher* matcher = matcher_for(traded)) {
                static_cast<void>(matcher->cancel(match.id)); // gone already, if it was all of it
            }
            _outbox.emplace_back(OrderCanceled{.client_order_id = match.id, .ts_venue = venue_time(now), .ts_local = now});
            return;
        }
        ++_stats.fills;
        placed.filled = placed.filled + match.quantity;
        if (placed.filled >= placed.quantity) {
            _placed.erase(it);
        }
        _outbox.emplace_back(fill);
    }

    void SimulatedExchange::charge(const FundingRate& funding) {
        const InstrumentId& instrument = funding.instrument_id();
        _funded_until.insert_or_assign(instrument, funding.funding_time());
        const Position* position = _account.position(instrument);
        const Instrument* traded = _instruments.find(instrument);
        if (position == nullptr || !position->is_open() || traded == nullptr) {
            return;
        }
        std::optional<Price<>> mark = funding.mark_price();
        if (const OrderMatcher* market = matcher(instrument); !mark && market != nullptr) {
            const auto bid = market->bid();
            const auto ask = market->ask();
            const auto mid = bid && ask ? midpoint(*bid, *ask) : std::nullopt;
            mark = mid ? mid : market->last();
        }
        if (!mark) {
            ++_stats.funding_unpriced;
            return;
        }
        const Currency& settlement = settlement_of(*traded);
        const auto amount = funding_due(*position, funding.rate(), *mark, settlement);
        if (!amount) {
            ++_stats.funding_unpriced; // too large to count, as unvalued as without a price
            return;
        }
        const FundingPayment payment{.instrument_id = instrument,
                                     .currency = settlement,
                                     .amount = *amount,
                                     .rate = funding.rate(),
                                     .mark_price = *mark,
                                     .ts_venue = funding.funding_time(),
                                     .ts_local = _clock.now()};
        if (_account.apply(payment)) {
            ++_stats.funding_payments;
            _last_funding = payment.ts_venue.since_epoch();
        } else {
            ++_stats.funding_unpriced;
        }
    }

    bool SimulatedExchange::covered(const CurrencyPair& pair, const SubmitCommand& command) const {
        const WorkingOrder& order = command.order;
        const bool buy = order.side == OrderSide::Buy;
        const Currency& spent = buy ? pair.quote_currency() : pair.base_currency();
        const Money<> held = _account.balance(spent.symbol()).value_or(Money<>(0, spent.precision()));
        const auto free = checked_sub(held, locked(spent));
        std::optional<Money<>> cost = Money<>(static_cast<SignedFixedValue>(order.leaves.raw()), order.leaves.precision());
        if (buy) {
            std::optional<Price<>> at = order.price ? order.price : order.trigger_price;
            if (const OrderMatcher* market = matcher(command.instrument); !at && market != nullptr) {
                at = market->ask() ? market->ask() : market->last();
            }
            if (!at) {
                return true; // no price to value it at: its fills are held to the balance instead
            }
            const auto paid = checked_mul(*at, order.leaves);
            cost = paid ? std::optional(*paid) : std::nullopt;
        }
        return free && cost && details::at_most(*cost, *free);
    }

    Money<> SimulatedExchange::locked(const Currency& currency) const {
        Money<> total(0, currency.precision());
        for (const auto& [id, placed]: _placed) {
            const Instrument* instrument = _instruments.find(placed.instrument);
            const auto* pair = instrument ? std::get_if<CurrencyPair>(instrument) : nullptr;
            if (pair == nullptr) {
                continue;
            }
            const auto leaves = checked_sub(placed.quantity, placed.filled);
            std::optional<Money<>> amount;
            if (placed.side == OrderSide::Sell && pair->base_currency().symbol() == currency.symbol() && leaves) {
                amount = Money<>(static_cast<SignedFixedValue>(leaves->raw()), leaves->precision());
            } else if (placed.side == OrderSide::Buy && pair->quote_currency().symbol() == currency.symbol() && leaves && placed.price) {
                amount = checked_mul(*placed.price, *leaves);
            }
            // At the currency's precision, rounded half away from zero, as the venue's figures are.
            const auto at_precision = amount ? rescale(*amount, currency.precision()) : std::nullopt;
            const auto sum = at_precision ? checked_add(total, *at_precision) : std::nullopt;
            total = sum.value_or(total);
        }
        return total;
    }

    void SimulatedExchange::report_balances() {
        std::vector<AccountBalance> balances;
        for (const auto& [symbol, balance]: _account.balances()) {
            const Currency* currency = _account.currency(symbol);
            const Money<> in_orders = locked(*currency);
            // A balance below what is locked is the account's to owe: no more can be locked than it holds.
            const Money<> held_back = in_orders > balance && balance.raw() >= 0 ? balance : in_orders;
            if (const auto reported = AccountBalance::from_total_locked(*currency, balance, held_back)) {
                balances.push_back(*reported);
            }
        }
        if (!handle_balances(balances)) {
            ++_stats.balances_untaken;
        }
    }

    void SimulatedExchange::flush() {
        if (_flushing) {
            return;
        }
        _flushing = true;
        // The orders' reports first, then the balances they moved, as a venue's push of its
        // wallet follows its orders'; a listener's commands meanwhile join the queue.
        while (!_outbox.empty() || (_balances_changed && _trades_pairs)) {
            if (_outbox.empty()) {
                _balances_changed = false;
                report_balances();
                continue;
            }
            const OrderEvent event = std::move(_outbox.front());
            _outbox.pop_front();
            static_cast<void>(handle_event(event));
        }
        _flushing = false;
    }
}
