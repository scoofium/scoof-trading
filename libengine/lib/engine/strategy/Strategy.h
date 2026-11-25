#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <concepts>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "engine/data/ComponentState.h"
#include "engine/data/DataEngineError.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/execution/ExecutionEngineError.h"
#include "engine/indicator/IndicatorBinding.h"
#include "engine/strategy/HistoryRange.h"
#include "engine/strategy/StrategyContext.h"
#include "engine/strategy/StrategyValue.h"
#include "engine/time/Clock.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"
#include "model/order/OrderParams.h"
#include "model/order/OrderSide.h"
#include "model/order/TimeInForce.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/TypePack.h"
#include "tools/str/CString.h"

namespace scoof {
    // The base of a trading strategy: subclass it, override the hooks it needs, and do the work
    // through the protected calls. Everything happens on the engine's thread, one call at a time.
    //
    // start() runs on_start(), where a strategy subscribes, binds its indicators, asks for the
    // history to warm them up, and sets its timers; stop() runs on_stop(), where it may cancel
    // its orders, then ends all of those, which the next start() makes again. The data a
    // strategy subscribes to comes to on_quote(), on_trade(), on_bar(), on_book(), on_funding()
    // and on_liquidation(), after the engine's aggregations and the indicators have taken it (see
    // INDICATOR_PRIORITY): an indicator a strategy reads in on_bar() has that bar already.
    //
    // Its orders go through the execution engine, with client ids of its own (see
    // next_order_id()); what becomes of them comes to on_order_event(), and the positions their
    // fills move to on_position(), while it runs. Positions are the account's, net per
    // instrument. Its id names it as their owner, so each strategy needs one of its own. A
    // strategy that must not act while an order of its own is under way asks
    // waiting_for_orders(), and is called back with on_orders_done() once they are all done.
    // What it shows of itself, for a dashboard, it gives to publish_value().
    //
    // Time is the context's Clock's, never the system's, so that a strategy behaves the same
    // live and in a backtest.
    template<MarketData... Ts>
    class Strategy {
    public:
        using Engine = DataEngine<Ts...>;
        using Bus = typename Engine::Bus;
        using Context = StrategyContext<Ts...>;
        using TimerId = std::uint64_t;

        Strategy(const std::string_view id, Context context):
            _id(id),
            _context(context) {}

        // Ends what it holds, without on_stop(): the context must still be there.
        virtual ~Strategy() {
            end_all();
        }

        Strategy(const Strategy&) = delete;
        Strategy& operator=(const Strategy&) = delete;

        [[nodiscard]]
        std::string_view id() const noexcept {
            return _id;
        }

        [[nodiscard]]
        ComponentState state() const noexcept {
            return _state;
        }

        // Runs on_start(); nothing if running already.
        void start() {
            if (_state == ComponentState::Running) {
                return;
            }
            _state = ComponentState::Running;
            _orders_started = now();
            _orders_made = 0;
            _waiting_for_orders = false;
            _done_with_position = false;
            _stopping = false;
            _listening = _context.execution.listen(_id, OrderListener{
                .on_event = [this](const Order& order, const OrderEvent& event) {
                    on_order_event(order, event);
                    orders_done_after(order, event);
                },
                .on_position = [this](const Position& position) {
                    on_position(position);
                    orders_done_after_position();
                },
            });
            on_start();
        }

        // Runs on_stop(), then ends the strategy's subscriptions, indicators and timers, and
        // drops the answers to its requests; nothing unless running.
        void stop() {
            if (_state != ComponentState::Running) {
                return;
            }
            // What becomes of the orders on_stop() cancels calls nothing back.
            _stopping = true;
            _waiting_for_orders = false;
            _done_with_position = false;
            on_stop();
            _state = ComponentState::Stopped;
            end_all();
        }

    protected:
        // ---- Hooks ------------------------------------------------------------------------

        virtual void on_start() {}
        virtual void on_stop() {}

        virtual void on_quote(const QuoteTick& /*quote*/) {}
        virtual void on_trade(const TradeTick& /*trade*/) {}
        virtual void on_bar(const Bar& /*bar*/) {}
        virtual void on_book(const OrderBookDeltas& /*deltas*/) {}
        virtual void on_funding(const FundingRate& /*funding*/) {}
        virtual void on_liquidation(const Liquidation& /*liquidation*/) {}

        // An event of one of its orders, with the order as it is after it.
        virtual void on_order_event(const Order& /*order*/, const OrderEvent& /*event*/) {}
        // A position a fill of one of its orders moved.
        virtual void on_position(const Position& /*position*/) {}
        // Its orders are all done, filled, canceled, rejected or expired, after
        // waiting_for_orders() found one open: for it to look at the market again, and act.
        // After the on_order_event() of the event that ended the last, or, a fill, after the
        // on_position() of the position it moved, so that the strategy acts from that. Not while
        // it stops.
        virtual void on_orders_done() {}

        // ---- Data ---------------------------------------------------------------------------

        // Subscribes to the T of `key`, through the engine, to its hook: an instrument id for
        // quotes, trades and books, a written bar type for bars. Counted: as many unsubscribe()
        // calls end it. False, changing nothing, unless running, or if the engine refuses it.
        template<typename T>
            requires one_of<T, Ts...>
        bool subscribe(const std::string_view key) {
            Feed* feed = acquire<T>(key);
            if (feed == nullptr) {
                return false;
            }
            if (feed->hooks++ == 0) {
                feed->hook = _context.bus.template subscribe<T>(Engine::template topic<T>(key), [this](const T& item) { deliver(item); });
            }
            return true;
        }

        // Ends one subscribe() of the T of `key`; false if there was none, or if the engine had
        // none to end, its client gone: the strategy's is ended all the same.
        template<typename T>
            requires one_of<T, Ts...>
        bool unsubscribe(const std::string_view key) {
            const auto it = _feeds.find(feed_key<T>(key));
            if (it == _feeds.end() || it->second.hooks == 0) {
                return false;
            }
            if (--it->second.hooks == 0) {
                it->second.hook = {};
            }
            return release(it);
        }

        // The T of `key` in `range`, oldest first, to `done`, once the engine's client answers:
        // perhaps at once, perhaps later; never once the strategy has stopped or gone. Nothing for
        // a request no client takes. False unless running.
        template<typename T>
            requires one_of<T, Ts...>
        bool request(const std::string_view key, const HistoryRange range, std::move_only_function<void(std::span<const T>)> done) {
            if (_state != ComponentState::Running) {
                return false;
            }
            const auto venue = venue_of<T>(key);
            const typename Engine::DataRequest request{.type = Engine::DataType::template of<T>(),
                                                       .key = CString<>(key),
                                                       .start = range.start,
                                                       .end = range.end,
                                                       .limit = range.limit,
                                                       .venue = venue ? std::optional(CString<>(*venue)) : std::nullopt};
            const std::weak_ptr<int> token = _token;
            auto handler = [token, done = std::make_shared<std::move_only_function<void(std::span<const T>)>>(std::move(done))](
                               typename Engine::RequestId, const std::span<const typename Engine::Data> data) {
                if (token.expired()) {
                    return; // stopped or gone meanwhile
                }
                std::vector<T> items;
                items.reserve(data.size());
                for (const auto& item: data) {
                    if (const T* typed = std::get_if<T>(&item)) {
                        items.push_back(*typed);
                    }
                }
                (*done)(items);
            };
            return _context.data.request(request, std::move(handler)).has_value();
        }

        // Keeps `computed`, an indicator, up to date from the T of `key`, which it subscribes to
        // through the engine, through `project`, ahead of the strategy's own hooks; until the
        // strategy stops. The indicator stays where it is, kept by the strategy: the pointer
        // returned is for the hooks to read it, and to warm it up with history. Null unless
        // running.
        template<typename T, typename I, typename Project>
            requires one_of<T, Ts...> && indicator::Feeds<T, I, Project>
        I* bind(const std::string_view key, I computed, Project project) {
            if (acquire<T>(key) == nullptr) {
                return nullptr;
            }
            auto binding = std::make_shared<indicator::IndicatorBinding<Bus, T, I, Project>>(_context.bus, Engine::template topic<T>(key), std::move(computed),
                                                                                             std::move(project));
            I* bound = &binding->indicator();
            _bindings.push_back(std::move(binding));
            return bound;
        }

        // ---- Orders -------------------------------------------------------------------------

        using OrderResult = std::expected<ClientOrderId, ExecutionEngineError>;

        // A client order id of the strategy's own: up to 10 letters and digits of its id, the
        // time it started, and a count, so that ids stay unique across its starts. Only letters
        // and digits, which every venue takes, OKX's 32 at most among them.
        [[nodiscard]]
        ClientOrderId next_order_id() {
            std::string prefix;
            for (const char c: _id) {
                if (prefix.size() < 10 && ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) {
                    prefix += c;
                }
            }
            return *ClientOrderId::from(std::format("{}{:013}{}", prefix, _orders_started.since_epoch().count(), ++_orders_made));
        }

        // Submits an order on `instrument` of `params`, given a client id of its own; its sizes
        // and prices are taken at the instrument's precisions, which they must fit exactly.
        OrderResult submit(const InstrumentId& instrument, OrderParams params) {
            if (_state != ComponentState::Running) {
                return std::unexpected(ExecutionEngineError::InvalidState);
            }
            const Instrument* found = _context.instruments.find(instrument);
            if (found == nullptr) {
                return std::unexpected(ExecutionEngineError::UnknownInstrument);
            }
            const InstrumentSpec& spec = spec_of(*found);
            const auto quantity = spec.make_quantity(params.quantity);
            const auto price = params.price ? spec.make_price(*params.price) : std::nullopt;
            const auto trigger = params.trigger_price ? spec.make_price(*params.trigger_price) : std::nullopt;
            if (!quantity || price.has_value() != params.price.has_value() || trigger.has_value() != params.trigger_price.has_value()) {
                return std::unexpected(ExecutionEngineError::InvalidOrder);
            }
            params.client_order_id = next_order_id();
            params.quantity = *quantity;
            params.price = price;
            params.trigger_price = trigger;
            auto order = Order::from(spec, params, now());
            if (!order) {
                return std::unexpected(ExecutionEngineError::InvalidOrder);
            }
            const auto submitted = _context.execution.submit(std::move(*order), _id);
            if (!submitted) {
                return std::unexpected(submitted.error());
            }
            return params.client_order_id;
        }

        OrderResult market(const InstrumentId& instrument, const OrderSide side, const Quantity quantity, const bool reduce_only = false) {
            return submit(instrument, OrderParams{.client_order_id = placeholder_id(), .side = side, .type = OrderType::Market, .quantity = quantity,
                                                  .time_in_force = TimeInForce::ImmediateOrCancel, .reduce_only = reduce_only});
        }

        OrderResult limit(const InstrumentId& instrument, const OrderSide side, const Quantity quantity, const Price price,
                          const TimeInForce time_in_force = TimeInForce::GoodTillCancel, const bool post_only = false, const bool reduce_only = false) {
            return submit(instrument, OrderParams{.client_order_id = placeholder_id(), .side = side, .type = OrderType::Limit, .quantity = quantity, .price = price,
                                                  .time_in_force = time_in_force, .post_only = post_only, .reduce_only = reduce_only});
        }

        // Asks for new terms of one of its open orders.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> modify(const ModifyOrder& command) {
            if (const auto mine = own(command.client_order_id); !mine) {
                return std::unexpected(mine.error());
            }
            return _context.execution.modify(command);
        }

        // Asks to cancel one of its open orders.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> cancel(const ClientOrderId& id) {
            if (const auto mine = own(id); !mine) {
                return std::unexpected(mine.error());
            }
            return _context.execution.cancel(id);
        }

        // Asks to cancel its open orders, of `instrument` if given; how many it asked to.
        std::size_t cancel_all(const std::optional<InstrumentId>& instrument = std::nullopt) {
            std::size_t asked = 0;
            for (const Order* order: open_orders()) {
                if ((!instrument || order->instrument_id() == *instrument) && _context.execution.cancel(order->client_order_id())) {
                    ++asked;
                }
            }
            return asked;
        }

        // One of its orders; null for another's, or none.
        [[nodiscard]]
        const Order* order(const ClientOrderId& id) const {
            return _context.execution.owner(id) == std::optional<std::string_view>(_id) ? _context.execution.order(id) : nullptr;
        }

        // Its open orders, by client id.
        [[nodiscard]]
        std::vector<const Order*> open_orders() const {
            return _context.execution.open_orders(_id);
        }

        // Whether an order of its own is open; if so, on_orders_done() comes once every one is
        // done. What a strategy asks before it acts on the market, so as not to act on top of
        // its last move while that is under way. Only after it asks: an order that is done
        // inside the call that sends it, as a simulated venue's may be, calls nothing back
        // while the strategy has yet to take in what it asked for.
        [[nodiscard]]
        bool waiting_for_orders() {
            if (open_orders().empty()) {
                return false;
            }
            _waiting_for_orders = !_stopping;
            return true;
        }

        // The account's position in `instrument`; null if nothing has moved it.
        [[nodiscard]]
        const Position* position(const InstrumentId& instrument) const {
            return _context.execution.position(instrument);
        }

        // ---- What it shows of itself -------------------------------------------------------

        // Shows `value` by `name`, for whoever subscribes to "strategy.<its id>.<name>" on the
        // bus, as a dashboard does: a flag, a whole number, a number, or text. Nothing unless
        // running, and nothing done when no one subscribes. `name` is a word of its own, without
        // '.', '*' or '?', which topics and their patterns are made of. A value goes to the
        // subscribers before this returns, and is theirs to copy: shown again, it replaces the one
        // before, as far as they keep only the latest.
        template<typename V> requires std::is_arithmetic_v<V> || std::convertible_to<const V&, std::string_view>
        void publish_value(const std::string_view name, const V& value) {
            if (_state != ComponentState::Running) {
                return;
            }
            _value_topic.assign(STRATEGY_VALUE_TOPIC);
            _value_topic.append(_id);
            _value_topic.push_back('.');
            _value_topic.append(name);
            StrategyValue::Value shown;
            if constexpr (std::is_same_v<V, bool>) {
                shown = value;
            } else if constexpr (std::is_integral_v<V>) {
                shown = static_cast<std::int64_t>(value);
            } else if constexpr (std::is_floating_point_v<V>) {
                shown = static_cast<double>(value);
            } else {
                shown = std::string_view(value);
            }
            // As many subscribers as there are, none among them.
            _context.bus.publish(_value_topic, StrategyValue{.strategy = _id, .name = name, .value = shown, .ts = now()});
        }

        // ---- Time ---------------------------------------------------------------------------

        [[nodiscard]]
        LocalTime now() const {
            return _context.clock.now();
        }

        // Calls `callback` once at `when`, unless cancelled or stopped first.
        TimerId at(const LocalTime when, std::move_only_function<void()> callback) {
            return schedule(when, std::nullopt, std::move(callback));
        }

        // Calls `callback` every `interval`, the first time an interval from now, each on time
        // however late the one before ran; until cancelled or stopped.
        TimerId every(const std::chrono::milliseconds interval, std::move_only_function<void()> callback) {
            const auto period = std::max(interval, std::chrono::milliseconds(1));
            return schedule(now() + period, period, std::move(callback));
        }

        // False if there is no such timer, or it has fired for good.
        bool cancel_timer(const TimerId id) {
            return _timers.erase(id) != 0;
        }

        [[nodiscard]]
        const Context& context() const noexcept {
            return _context;
        }

    private:
        // What the strategy holds of one (type, key): its subscriptions through the engine, and
        // those of them its hook takes.
        struct Feed final {
            typename Engine::DataType type;
            std::string key;
            std::optional<std::string> venue;
            std::size_t engine_count = 0;
            std::size_t hooks = 0;
            typename Bus::Subscription hook{};
        };
        using FeedKey = std::pair<std::size_t, std::string>;

        struct Timer final {
            LocalTime due;
            std::optional<std::chrono::milliseconds> interval; // repeating, if set
            std::move_only_function<void()> callback;
            ClockTimer handle;
        };

        template<typename T>
        [[nodiscard]]
        static FeedKey feed_key(const std::string_view key) {
            return {Engine::DataType::template of<T>().index(), std::string(key)};
        }

        // The venue of `key`'s instrument, for the engine to route by.
        template<typename T>
        [[nodiscard]]
        static std::optional<std::string> venue_of(const std::string_view key) {
            if constexpr (std::is_same_v<T, Bar>) {
                const auto type = BarType::from(key);
                return type ? std::optional(std::string(type->instrument_id().venue())) : std::nullopt;
            } else {
                const auto id = InstrumentId::from(key);
                return id ? std::optional(std::string(id->venue())) : std::nullopt;
            }
        }

        // Subscribes once more to the T of `key` through the engine.
        template<typename T>
        Feed* acquire(const std::string_view key) {
            if (_state != ComponentState::Running) {
                return nullptr;
            }
            auto it = _feeds.find(feed_key<T>(key));
            if (it == _feeds.end()) {
                it = _feeds.emplace(feed_key<T>(key), Feed{.type = Engine::DataType::template of<T>(), .key = std::string(key), .venue = venue_of<T>(key)}).first;
            }
            Feed& feed = it->second;
            const auto subscribed = _context.data.execute(typename Engine::Subscribe{
                .type = feed.type, .key = CString<>(feed.key), .venue = feed.venue ? std::optional(CString<>(*feed.venue)) : std::nullopt});
            if (!subscribed) {
                if (feed.engine_count == 0) {
                    _feeds.erase(it);
                }
                return nullptr;
            }
            ++feed.engine_count;
            return &feed;
        }

        // Ends one of the engine subscriptions of `it`, and the feed with the last; false if the
        // engine had none to end, which the strategy no longer counts either.
        bool release(const typename std::map<FeedKey, Feed>::iterator it) {
            Feed& feed = it->second;
            const bool ended = unsubscribe_engine(feed).has_value();
            if (--feed.engine_count == 0) {
                _feeds.erase(it);
            }
            return ended;
        }

        [[nodiscard]]
        std::expected<void, DataEngineError> unsubscribe_engine(const Feed& feed) {
            return _context.data.execute(typename Engine::Unsubscribe{
                .type = feed.type, .key = CString<>(feed.key), .venue = feed.venue ? std::optional(CString<>(*feed.venue)) : std::nullopt});
        }

        void deliver(const QuoteTick& quote) {
            on_quote(quote);
        }

        void deliver(const TradeTick& trade) {
            on_trade(trade);
        }

        void deliver(const Bar& bar) {
            on_bar(bar);
        }

        void deliver(const OrderBookDeltas& deltas) {
            on_book(deltas);
        }

        void deliver(const FundingRate& funding) {
            on_funding(funding);
        }

        void deliver(const Liquidation& liquidation) {
            on_liquidation(liquidation);
        }

        TimerId schedule(const LocalTime due, const std::optional<std::chrono::milliseconds> interval, std::move_only_function<void()> callback) {
            const TimerId id = _next_timer++;
            Timer& timer = _timers.try_emplace(id, Timer{.due = due, .interval = interval, .callback = std::move(callback), .handle = {}}).first->second;
            arm(id, timer);
            return id;
        }

        void arm(const TimerId id, Timer& timer) {
            timer.handle = _context.clock.at(timer.due, [this, id] { fire(id); });
        }

        void fire(const TimerId id) {
            const auto it = _timers.find(id);
            if (it == _timers.end()) {
                return;
            }
            Timer& timer = it->second;
            if (!timer.interval) {
                auto callback = std::move(timer.callback);
                _timers.erase(it); // fired for good: the callback may set timers anew
                callback();
                return;
            }
            // The next, before the callback, which may cancel it, or stop the strategy: so it runs
            // from here, not from the timer.
            timer.due = timer.due + *timer.interval;
            arm(id, timer);
            auto callback = std::move(timer.callback);
            callback();
            if (const auto again = _timers.find(id); again != _timers.end()) {
                again->second.callback = std::move(callback);
            }
        }

        // Whether `id` is one of its orders, and it is running.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> own(const ClientOrderId& id) const {
            if (_state != ComponentState::Running) {
                return std::unexpected(ExecutionEngineError::InvalidState);
            }
            if (_context.execution.owner(id) != std::optional<std::string_view>(_id)) {
                return std::unexpected(ExecutionEngineError::UnknownOrder);
            }
            return {};
        }

        // Stands for the id submit() gives an order made by market() or limit().
        [[nodiscard]]
        static ClientOrderId placeholder_id() {
            return *ClientOrderId::from("pending");
        }

        // Ends the subscriptions, bindings, timers, pending answers, and what it hears of its
        // orders.
        // Calls on_orders_done() once the event of `order` ended the last open one, if waiting:
        // now, or with the position, for a fill, which comes before the position it moves.
        void orders_done_after(const Order& order, const OrderEvent& event) {
            if (!_waiting_for_orders || _stopping || !order.is_closed() || !open_orders().empty()) {
                return;
            }
            _waiting_for_orders = false;
            if (std::holds_alternative<OrderFilled>(event)) {
                _done_with_position = true;
                return;
            }
            on_orders_done();
        }

        void orders_done_after_position() {
            if (!_done_with_position || _stopping) {
                return;
            }
            _done_with_position = false;
            on_orders_done();
        }

        void end_all() {
            _listening.end();
            _token = std::make_shared<int>(0); // answers to earlier requests are dropped
            _timers.clear();
            _bindings.clear();
            for (auto& [key, feed]: _feeds) {
                feed.hook = {};
                for (std::size_t i = 0; i < feed.engine_count; ++i) {
                    // Refused, the engine has no more of them to end: its client is gone, or
                    // they were ended already.
                    if (!unsubscribe_engine(feed)) {
                        break;
                    }
                }
            }
            _feeds.clear();
        }

        std::string _id;
        Context _context;
        ComponentState _state = ComponentState::Ready;
        std::string _value_topic; // publish_value()'s, kept so as not to allocate one each time
        bool _waiting_for_orders = false; // for its orders to be done, to call on_orders_done()
        bool _done_with_position = false; // done by a fill: on_orders_done() comes with its position
        bool _stopping = false;           // on_stop() runs: nothing is called back

        std::map<FeedKey, Feed> _feeds;
        std::vector<std::shared_ptr<void>> _bindings; // IndicatorBindings, of any type
        std::unordered_map<TimerId, Timer> _timers;
        TimerId _next_timer = 1;
        std::shared_ptr<int> _token = std::make_shared<int>(0); // held weakly by pending answers

        ExecutionEngine::Listening _listening;
        LocalTime _orders_started{}; // when it started: part of its order ids
        std::uint64_t _orders_made = 0;
    };
}
