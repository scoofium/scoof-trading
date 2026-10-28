#include "robot/redis/RedisPublisher.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "connect/redis/message/RedisResult.h"
#include "model/DataTraits.h"
#include "model/domain/Currency.h"
#include "model/domain/Money.h"
#include "model/instrument/Instrument.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/MarkedPosition.h"
#include "model/position/PositionSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "protocol/redis/Absent.h"
#include "protocol/redis/Codec.h"
#include "tools/str/CStringMap.h"

namespace scoof::robot {
    // What the client's handlers share with the publisher. They may run after it is gone, until
    // the client is, so they hold this and do nothing once `alive` is false.
    struct RedisPublisher::Shared final {
        Reporter* reporter;
        RedisPublisherStats stats{};
        std::size_t pending = 0;
        bool failing = false;  // told the reporter of a failure, and not yet of a success since
        bool dropping = false; // told the reporter that requests are dropped, and not yet that one went
        bool alive = true;

        void answered(const redis::RedisResult& result) {
            pending -= 1;
            if (!alive) {
                return;
            }
            // A command the server refused, such as one on a key of another type.
            const redis::RedisReply* refused = nullptr;
            for (std::size_t i = 0; result && i < result->size() && refused == nullptr; ++i) {
                if ((*result)[i].is_error()) {
                    refused = &(*result)[i];
                }
            }
            if (result && refused == nullptr) {
                if (failing) {
                    failing = false;
                    reporter->info("redis: publishing again");
                }
                return;
            }
            stats.failed += 1;
            if (failing) {
                return;
            }
            failing = true;
            if (!result) {
                reporter->error("redis: publishing failed: {}{}", result.error().error.message(), result.error().detail.empty() ? "" : ": " + result.error().detail);
            } else {
                // An error reply's value is the server's own words.
                reporter->error("redis: a command was refused: {}", refused->root().value);
            }
        }
    };

    namespace {
        // The currency funding is paid in: a contract's settlement currency, else its prices'.
        const Currency& funding_currency_of(const Instrument& instrument) {
            return std::visit([](const auto& kind) -> const Currency& {
                if constexpr (requires { kind.settlement_currency(); }) {
                    return kind.settlement_currency();
                } else {
                    return kind.quote_currency();
                }
            }, instrument);
        }

        // What the positions' profits come to in one currency: realized, unrealized at their
        // marks, funding, and commissions, which pnl() sums.
        struct Totals final {
            Money<> realized{0, 0};
            Money<> unrealized{0, 0};
            Money<> funding{0, 0};
            Money<> commissions{0, 0};
            std::size_t unmarked = 0; // open positions without a mark, left out of unrealized
            bool overflowed = false;  // a sum beyond what a Money holds: nothing to show

            void sum(Money<>& into, const Money<> amount) {
                if (const auto total = checked_add_finer(into, amount)) {
                    into = *total;
                } else {
                    overflowed = true;
                }
            }

            [[nodiscard]]
            std::optional<Money<>> pnl() const {
                if (overflowed) {
                    return std::nullopt;
                }
                auto total = checked_add_finer(realized, unrealized);
                total = total ? checked_add_finer(*total, funding) : std::nullopt;
                return total ? checked_add_finer(*total, -commissions) : std::nullopt;
            }
        };

        // The Totals of each currency the positions' profits are in.
        class EquityTotals final {
        public:
            void add(const Instrument& instrument, const MarkedPosition& marked) {
                const Position& position = marked.position();
                Totals& quoted = of(quote_currency_of(instrument).symbol());
                quoted.sum(quoted.realized, position.realized_pnl());
                if (const auto unrealized = marked.unrealized_pnl()) {
                    quoted.sum(quoted.unrealized, *unrealized);
                } else if (position.is_open()) {
                    quoted.unmarked += 1;
                }
                Totals& funded = of(funding_currency_of(instrument).symbol());
                funded.sum(funded.funding, position.funding());
                for (const Commission& commission: position.commissions()) {
                    Totals& charged = of(commission.currency.symbol());
                    charged.sum(charged.commissions, commission.amount);
                }
            }

            [[nodiscard]]
            const CStringMap<Totals, Currency::MAX_SYM_LEN>& by_currency() const noexcept {
                return _totals;
            }

        private:
            Totals& of(const std::string_view currency) {
                return _totals.try_emplace(CString<Currency::MAX_SYM_LEN>::from_unchecked(currency)).first->second;
            }

            CStringMap<Totals, Currency::MAX_SYM_LEN> _totals;
        };

        // Last of all that takes the strategies' values on the bus, so that it writes what they
        // came to.
        constexpr int VALUE_PRIORITY = std::numeric_limits<int>::min();

        // A value a strategy shows, as text: flags as 1 or 0, which a chart plots too.
        std::string text_of(const StrategyValue::Value& value) {
            return std::visit([]<typename V>(const V& shown) -> std::string {
                if constexpr (std::is_same_v<V, bool>) {
                    return shown ? "1" : "0";
                } else if constexpr (std::is_same_v<V, std::string_view>) {
                    return std::string(shown);
                } else if constexpr (std::is_same_v<V, std::int64_t>) {
                    return std::to_string(shown);
                } else {
                    return std::format("{}", shown); // the shortest that reads back the same
                }
            }, value);
        }

        // How often the meta is written again, as Redis may have been restarted meanwhile.
        constexpr auto META_EVERY = std::chrono::minutes(1);

        // A decimal's text, its name and value appended to `fields`, if it has one.
        template<typename T>
        void add_field(std::vector<std::string>& fields, const std::string_view name, const std::optional<T>& value) {
            if (value) {
                fields.emplace_back(name);
                fields.push_back(std::format("{}", *value));
            }
        }

    }

    RedisPublisher::RedisPublisher(Node& node, const redis::RedisClient& client, Reporter& reporter, RedisPublisherConfig config):
        _node(node),
        _client(client),
        _config(std::move(config)),
        _shared(std::make_shared<Shared>(Shared{.reporter = &reporter})),
        _fills_key(_config.prefix + ":fills"),
        _equity_key(_config.prefix + ":equity"),
        _positions_key(_config.prefix + ":positions") {
        _listening = _node.execution().listen_all({
            .on_event = [this](const Order& order, const OrderEvent& event) { on_event(order, event); },
            .on_position = [this](const Position& position) { on_position(position); },
        });
        _values = _node.bus().template subscribe<StrategyValue>(std::string(STRATEGY_VALUE_TOPIC) + "*",
                                                                [this](const StrategyValue& value) { on_value(value); }, VALUE_PRIORITY);
        // The market the strategies subscribe to, as they take it: after them.
        _trades = _node.bus().template subscribe<TradeTick>(std::format("data.{}.*", DataTraits<TradeTick>::name),
                                                            [this](const TradeTick& trade) { on_trade(trade); }, VALUE_PRIORITY);
        _quotes = _node.bus().template subscribe<QuoteTick>(std::format("data.{}.*", DataTraits<QuoteTick>::name),
                                                            [this](const QuoteTick& quote) { on_quote(quote); }, VALUE_PRIORITY);
        redis::RedisRequest meta;
        add_meta(meta, _node.clock().now());
        if (!meta.empty()) {
            send(std::move(meta));
        }
        schedule();
    }

    RedisPublisher::~RedisPublisher() {
        _shared->alive = false;
    }

    const RedisPublisherStats& RedisPublisher::stats() const noexcept {
        return _shared->stats;
    }

    void RedisPublisher::on_event(const Order& order, const OrderEvent& event) {
        const auto* fill = std::get_if<OrderFilled>(&event);
        if (fill == nullptr) {
            return;
        }
        auto args = stream_entry(); // the fill has times of its own
        redis::encode(*fill, args);
        args.emplace_back("strategy");
        args.emplace_back(_node.execution().owner(order.client_order_id()).value_or(""));
        redis::RedisRequest request;
        request.push_range("XADD", _fills_key, args);
        send(std::move(request));
    }

    void RedisPublisher::on_position(const Position& position) {
        const auto known = std::ranges::find(_positions, position.instrument_id(), &Known::id);
        if (known == _positions.end()) {
            _positions.push_back(Known{.id = position.instrument_id(), .changed = true});
        } else {
            known->changed = true;
        }
    }

    RedisPublisher::Interval& RedisPublisher::interval_of(const InstrumentId& instrument) {
        // Found first: a key of an id that long is a heap block to make.
        if (const auto it = _prices.find(instrument.value()); it != _prices.end()) {
            return it->second;
        }
        return _prices.try_emplace(CString<>(instrument.value())).first->second;
    }

    void RedisPublisher::on_trade(const TradeTick& trade) {
        Interval& interval = interval_of(trade.instrument_id());
        const Price<> price = trade.price();
        // The prices of one instrument share its precision; one that does not is taken as the
        // close alone, rather than compared with the others.
        if (!interval.open || interval.open->precision() != price.precision()) {
            interval.open = interval.high = interval.low = price;
        } else {
            interval.high = std::max(*interval.high, price);
            interval.low = std::min(*interval.low, price);
        }
        interval.close = price;
        const auto volume = interval.volume ? checked_add(*interval.volume, trade.size()) : std::optional(trade.size());
        interval.volume = volume ? volume : interval.volume;
        interval.trades += 1;
        interval.changed = true;
    }

    void RedisPublisher::on_quote(const QuoteTick& quote) {
        Interval& interval = interval_of(quote.instrument_id());
        interval.bid = quote.bid();
        interval.ask = quote.ask();
        interval.changed = true;
    }

    void RedisPublisher::add_prices(redis::RedisRequest& request, const std::chrono::milliseconds now) {
        for (auto& [id, interval]: _prices) {
            if (!interval.changed) {
                continue;
            }
            auto entry = stream_entry(now);
            add_field(entry, "open", interval.open);
            add_field(entry, "high", interval.high);
            add_field(entry, "low", interval.low);
            add_field(entry, "close", interval.close);
            add_field(entry, "volume", interval.volume);
            entry.emplace_back("trades");
            entry.push_back(std::to_string(interval.trades));
            add_field(entry, "bid", interval.bid);
            add_field(entry, "ask", interval.ask);
            request.push_range("XADD", std::format("{}:prices:{}", _config.prefix, id.view()), entry);
            request.push("SADD", _config.prefix + ":instruments", id.view());
            interval.start_again();
        }
    }

    void RedisPublisher::add_meta(redis::RedisRequest& request, const std::chrono::milliseconds now) {
        if (_config.meta.empty() || (_meta_written && now - *_meta_written < META_EVERY)) {
            return;
        }
        _meta_written = now;
        std::vector<std::string> fields;
        for (const auto& [name, value]: _config.meta) {
            fields.push_back(name);
            fields.push_back(value);
        }
        request.push_range("HSET", _config.prefix + ":meta", fields);
    }

    void RedisPublisher::on_value(const StrategyValue& value) {
        auto strategy = _strategies.find(value.strategy);
        if (strategy == _strategies.end()) {
            strategy = _strategies.try_emplace(CString<>(value.strategy)).first;
        }
        std::string text = text_of(value.value);
        auto shown = strategy->second.values.find(value.name);
        if (shown == strategy->second.values.end()) {
            strategy->second.values.try_emplace(CString<>(value.name), Shown{.text = std::move(text), .changed = true});
        } else if (shown->second.text != text) {
            shown->second.text = std::move(text);
            shown->second.changed = true;
        } else {
            return;
        }
        strategy->second.changed = true;
    }

    void RedisPublisher::add_values(redis::RedisRequest& request, const std::chrono::milliseconds now) {
        std::vector<std::string> fields;
        for (auto& [id, strategy]: _strategies) {
            if (!strategy.changed) {
                continue;
            }
            strategy.changed = false;
            fields.clear();
            for (auto& [name, shown]: strategy.values) {
                if (shown.changed) {
                    shown.changed = false;
                    fields.emplace_back(name.view());
                    fields.push_back(shown.text);
                }
            }
            const std::string key = std::format("{}:strategy:{}", _config.prefix, id.view());
            request.push_range("HSET", key, fields);
            auto entry = stream_entry(now);
            entry.insert(entry.end(), fields.begin(), fields.end());
            request.push_range("XADD", key + ":values", entry);
            request.push("SADD", _config.prefix + ":strategies", id.view());
        }
    }

    void RedisPublisher::schedule() {
        if (_config.every.count() <= 0) {
            return;
        }
        Clock& clock = _node.clock();
        _timer = clock.at(clock.now() + _config.every, [this] {
            publish();
            schedule();
        });
    }

    std::optional<Price<>> RedisPublisher::mark(const Position& position) const {
        const std::string_view key = position.instrument_id().value();
        if (const QuoteTick* quote = _node.data().template last<QuoteTick>(key)) {
            return position.side() == PositionSide::Short ? quote->ask() : quote->bid();
        }
        if (const TradeTick* trade = _node.data().template last<TradeTick>(key)) {
            return trade->price();
        }
        return std::nullopt;
    }

    void RedisPublisher::publish() {
        const auto now = _node.clock().now();
        redis::RedisRequest request;
        add_meta(request, now);
        add_values(request, now);
        add_prices(request, now);
        add_positions(request, now);
        if (!request.empty()) {
            send(std::move(request));
        }
    }

    void RedisPublisher::add_positions(redis::RedisRequest& request, const std::chrono::milliseconds now) {
        EquityTotals totals;
        std::vector<std::string> fields;
        for (Known& known: _positions) {
            const Position* position = _node.execution().position(known.id);
            const Instrument* instrument = _node.instruments().find(known.id);
            if (position == nullptr || instrument == nullptr) {
                continue; // forgotten since, as by a reset
            }
            const MarkedPosition marked(*position, mark(*position));
            const std::string key = std::format("{}:position:{}", _config.prefix, known.id.value());
            // Every field, "" for none, so that the hash keeps nothing of the position before.
            fields.clear();
            redis::encode(marked, fields, redis::Absent::empty);
            request.push_range("HSET", key, fields);
            request.push("SADD", _positions_key, known.id.value());
            // Its history: each interval it moved, or is open, and so worth something else.
            if (known.changed || position->is_open()) {
                known.changed = false;
                auto entry = stream_entry(now);
                redis::encode(marked, entry);
                request.push_range("XADD", key + ":history", entry);
            }
            totals.add(*instrument, marked);
        }

        for (const auto& [currency, sums]: totals.by_currency()) {
            const auto pnl = sums.pnl();
            if (!pnl) {
                continue; // beyond what a Money holds: nothing to show
            }
            auto entry = stream_entry(now);
            for (auto [name, value]: std::initializer_list<std::pair<std::string_view, std::string>>{
                     {"currency", std::string(currency.view())},
                     {"realized_pnl", std::format("{}", sums.realized)},
                     {"unrealized_pnl", std::format("{}", sums.unrealized)},
                     {"funding", std::format("{}", sums.funding)},
                     {"commissions", std::format("{}", sums.commissions)},
                     {"pnl", std::format("{}", *pnl)},
                     {"unmarked", std::to_string(sums.unmarked)},
                 }) {
                entry.emplace_back(name);
                entry.push_back(std::move(value));
            }
            request.push_range("XADD", _equity_key, entry);
        }
    }

    std::vector<std::string> RedisPublisher::stream_entry(const std::optional<std::chrono::milliseconds> ts) const {
        std::vector<std::string> entry{"MAXLEN", "~", std::to_string(_config.max_len), "*"};
        if (ts) {
            entry.emplace_back("ts");
            entry.push_back(std::to_string(ts->count()));
        }
        return entry;
    }

    void RedisPublisher::send(redis::RedisRequest request) {
        Shared& shared = *_shared;
        if (shared.pending >= _config.max_pending) {
            shared.stats.dropped += 1;
            if (!shared.dropping) {
                shared.dropping = true;
                shared.reporter->error("redis: {} requests unanswered; dropping what comes until they are", shared.pending);
            }
            return;
        }
        if (shared.dropping) {
            shared.dropping = false;
            shared.reporter->info("redis: sending again, {} requests dropped so far", shared.stats.dropped);
        }
        shared.pending += 1;
        shared.stats.sent += 1;
        _client.execute(std::move(request), [shared = _shared](const redis::RedisResult& result) { shared->answered(result); });
    }
}
