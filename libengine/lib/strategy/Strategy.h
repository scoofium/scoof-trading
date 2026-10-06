#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "TypePack.h"
#include "bar/Bar.h"
#include "bar/BarType.h"
#include "book/OrderBookDeltas.h"
#include "data/ComponentState.h"
#include "domain/InstrumentId.h"
#include "indicator/IndicatorBinding.h"
#include "str/CString.h"
#include "strategy/StrategyContext.h"
#include "time/Clock.h"

namespace scoof {
    // Which past data a Strategy asks for: what falls from `start` to `end`, both included, and
    // of that the newest `limit`.
    struct HistoryRange final {
        std::optional<std::chrono::milliseconds> start{};
        std::optional<std::chrono::milliseconds> end{};
        std::optional<std::size_t> limit{};
    };

    // The base of a trading strategy: subclass it, override the hooks it needs, and do the work
    // through the protected calls. Everything happens on the engine's thread, one call at a time.
    //
    // start() runs on_start(), where a strategy subscribes, binds its indicators, asks for the
    // history to warm them up, and sets its timers; stop() runs on_stop(), then ends all of
    // those, which the next start() makes again. The data a strategy subscribes to comes to
    // on_quote(), on_trade(), on_bar() and on_book(), after the engine's aggregations and the
    // indicators have taken it (see INDICATOR_PRIORITY): an indicator a strategy reads in
    // on_bar() has that bar already.
    //
    // Time is the context's Clock's, never the system's, so that a strategy behaves the same
    // live and in a backtest.
    //
    // A skeleton for now: orders come with the execution engine.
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
            on_start();
        }

        // Runs on_stop(), then ends the strategy's subscriptions, indicators and timers, and
        // drops the answers to its requests; nothing unless running.
        void stop() {
            if (_state != ComponentState::Running) {
                return;
            }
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

        // Ends one subscribe() of the T of `key`; false if there was none.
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
            release(it);
            return true;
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

        // ---- Time ---------------------------------------------------------------------------

        [[nodiscard]]
        std::chrono::milliseconds now() const {
            return _context.clock.now();
        }

        // Calls `callback` once at `when`, unless cancelled or stopped first.
        TimerId at(const std::chrono::milliseconds when, std::move_only_function<void()> callback) {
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
            std::chrono::milliseconds due;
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

        // Ends one of the engine subscriptions of `it`, and the feed with the last.
        void release(const typename std::map<FeedKey, Feed>::iterator it) {
            Feed& feed = it->second;
            unsubscribe_engine(feed);
            if (--feed.engine_count == 0) {
                _feeds.erase(it);
            }
        }

        void unsubscribe_engine(const Feed& feed) {
            static_cast<void>(_context.data.execute(typename Engine::Unsubscribe{
                .type = feed.type, .key = CString<>(feed.key), .venue = feed.venue ? std::optional(CString<>(*feed.venue)) : std::nullopt}));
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

        TimerId schedule(const std::chrono::milliseconds due, const std::optional<std::chrono::milliseconds> interval, std::move_only_function<void()> callback) {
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
            timer.due += *timer.interval;
            arm(id, timer);
            auto callback = std::move(timer.callback);
            callback();
            if (const auto again = _timers.find(id); again != _timers.end()) {
                again->second.callback = std::move(callback);
            }
        }

        // Ends the subscriptions, bindings, timers and pending answers.
        void end_all() {
            _token = std::make_shared<int>(0); // answers to earlier requests are dropped
            _timers.clear();
            _bindings.clear();
            for (auto& [key, feed]: _feeds) {
                feed.hook = {};
                for (std::size_t i = 0; i < feed.engine_count; ++i) {
                    unsubscribe_engine(feed);
                }
            }
            _feeds.clear();
        }

        std::string _id;
        Context _context;
        ComponentState _state = ComponentState::Ready;

        std::map<FeedKey, Feed> _feeds;
        std::vector<std::shared_ptr<void>> _bindings; // IndicatorBindings, of any type
        std::unordered_map<TimerId, Timer> _timers;
        TimerId _next_timer = 1;
        std::shared_ptr<int> _token = std::make_shared<int>(0); // held weakly by pending answers
    };
}
