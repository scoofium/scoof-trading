#include "robot/redis/RedisPublisher.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <limits>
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
        // What one currency's profits come to over the positions.
        struct Totals final {
            Money<> realized{0, 0};
            Money<> unrealized{0, 0};
            Money<> funding{0, 0};
            Money<> commissions{0, 0};
            std::size_t unmarked = 0;
            bool overflowed = false;

            void add(Money<>& to, const Money<> amount) {
                if (const auto sum = checked_add_finer(to, amount)) {
                    to = *sum;
                } else {
                    overflowed = true;
                }
            }
        };

        using CurrencyTotals = CStringMap<Totals, Currency::MAX_SYM_LEN>;

        Totals& totals_of(CurrencyTotals& totals, const std::string_view currency) {
            const auto it = totals.find(currency);
            if (it != totals.end()) {
                return it->second;
            }
            return totals.emplace(CString<Currency::MAX_SYM_LEN>::from_unchecked(currency), Totals{}).first->second;
        }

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

        // "MAXLEN ~ <max_len> *", which comes before an entry's fields in XADD.
        std::vector<std::string> xadd_args(const std::size_t max_len) {
            return {"MAXLEN", "~", std::to_string(max_len), "*"};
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
        add_meta(meta);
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
        auto args = xadd_args(_config.max_len);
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

    void RedisPublisher::on_trade(const TradeTick& trade) {
        auto at = _prices.find(trade.instrument_id().value());
        if (at == _prices.end()) {
            at = _prices.try_emplace(CString<>(trade.instrument_id().value())).first;
        }
        Interval& interval = at->second;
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
        auto at = _prices.find(quote.instrument_id().value());
        if (at == _prices.end()) {
            at = _prices.try_emplace(CString<>(quote.instrument_id().value())).first;
        }
        at->second.bid = quote.bid();
        at->second.ask = quote.ask();
        at->second.changed = true;
    }

    void RedisPublisher::add_prices(redis::RedisRequest& request) {
        const auto now = std::to_string(_node.clock().now().count());
        for (auto& [id, interval]: _prices) {
            if (!interval.changed) {
                continue;
            }
            auto entry = xadd_args(_config.max_len);
            entry.emplace_back("ts");
            entry.push_back(now);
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
            // The trades start again; the quote stands until the next.
            interval.open.reset();
            interval.high.reset();
            interval.low.reset();
            interval.close.reset();
            interval.volume.reset();
            interval.trades = 0;
            interval.changed = false;
        }
    }

    void RedisPublisher::add_meta(redis::RedisRequest& request) {
        const auto now = _node.clock().now();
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

    void RedisPublisher::add_values(redis::RedisRequest& request) {
        const auto now = std::to_string(_node.clock().now().count());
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
            auto entry = xadd_args(_config.max_len);
            entry.emplace_back("ts");
            entry.push_back(now);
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
        redis::RedisRequest request;
        add_meta(request);
        add_values(request);
        add_prices(request);
        // The positions and their equity, once one is known.
        if (_positions.empty()) {
            if (!request.empty()) {
                send(std::move(request));
            }
            return;
        }
        CurrencyTotals totals;
        std::vector<std::string> fields;
        const auto stamp = std::to_string(_node.clock().now().count());
        for (Known& known: _positions) {
            const InstrumentId& id = known.id;
            const Position* position = _node.execution().position(id);
            const Instrument* instrument = _node.instruments().find(id);
            if (position == nullptr || instrument == nullptr) {
                continue; // forgotten since, as by a reset
            }
            // Every field, "" for none, so that the hash keeps nothing of the position before.
            const MarkedPosition marked(*position, mark(*position));
            fields.clear();
            redis::encode(marked, fields, redis::Absent::empty);
            request.push_range("HSET", std::format("{}:position:{}", _config.prefix, id.value()), fields);
            request.push("SADD", _positions_key, id.value());
            // Its history: each interval it moved, or is open, and so worth something else.
            if (known.changed || position->is_open()) {
                known.changed = false;
                auto entry = xadd_args(_config.max_len);
                entry.emplace_back("ts");
                entry.push_back(stamp);
                redis::encode(marked, entry);
                request.push_range("XADD", std::format("{}:position:{}:history", _config.prefix, id.value()), entry);
            }

            Totals& quoted = totals_of(totals, quote_currency_of(*instrument).symbol());
            quoted.add(quoted.realized, position->realized_pnl());
            if (const auto unrealized = marked.unrealized_pnl()) {
                quoted.add(quoted.unrealized, *unrealized);
            } else if (position->is_open()) {
                quoted.unmarked += 1;
            }
            Totals& funded = totals_of(totals, funding_currency_of(*instrument).symbol());
            funded.add(funded.funding, position->funding());
            for (const Commission& commission: position->commissions()) {
                Totals& charged = totals_of(totals, commission.currency.symbol());
                charged.add(charged.commissions, commission.amount);
            }
        }

        const auto now = std::to_string(_node.clock().now().count());
        for (auto& [currency, sums]: totals) {
            auto pnl = checked_add_finer(sums.realized, sums.unrealized);
            pnl = pnl ? checked_add_finer(*pnl, sums.funding) : std::nullopt;
            pnl = pnl ? checked_add_finer(*pnl, -sums.commissions) : std::nullopt;
            if (!pnl || sums.overflowed) {
                continue; // beyond what a Money holds: nothing to show
            }
            auto args = xadd_args(_config.max_len);
            const auto field = [&args](const std::string_view name, std::string value) {
                args.emplace_back(name);
                args.push_back(std::move(value));
            };
            field("ts", now);
            field("currency", std::string(currency.view()));
            field("realized_pnl", std::format("{}", sums.realized));
            field("unrealized_pnl", std::format("{}", sums.unrealized));
            field("funding", std::format("{}", sums.funding));
            field("commissions", std::format("{}", sums.commissions));
            field("pnl", std::format("{}", *pnl));
            field("unmarked", std::to_string(sums.unmarked));
            request.push_range("XADD", _equity_key, args);
        }
        if (!request.empty()) {
            send(std::move(request));
        }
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
