#include "robot/redis/RedisPublisher.h"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>
#include <variant>

#include "connect/redis/message/RedisResult.h"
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
        bool failing = false; // told the reporter of a failure, and not yet of a success since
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
        if (std::ranges::find(_instruments, position.instrument_id()) == _instruments.end()) {
            _instruments.push_back(position.instrument_id());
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
        if (_instruments.empty()) {
            return;
        }
        redis::RedisRequest request;
        CurrencyTotals totals;
        std::vector<std::string> fields;
        for (const InstrumentId& id: _instruments) {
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
        if (_shared->pending >= _config.max_pending) {
            _shared->stats.dropped += 1;
            return;
        }
        _shared->pending += 1;
        _shared->stats.sent += 1;
        _client.execute(std::move(request), [shared = _shared](const redis::RedisResult& result) { shared->answered(result); });
    }
}
