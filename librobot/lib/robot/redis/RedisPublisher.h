#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "connect/redis/RedisClient.h"
#include "connect/redis/message/RedisRequest.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/strategy/StrategyValue.h"
#include "engine/time/ClockTimer.h"
#include "model/domain/InstrumentId.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/BarType.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "model/position/Position.h"
#include "robot/Robot.h"
#include "robot/redis/RedisPublisherConfig.h"
#include "robot/redis/RedisPublisherStats.h"
#include "robot/report/Reporter.h"
#include "tools/str/CStringMap.h"

namespace scoof::robot {
    // Writes what the robot's trading comes to into Redis, for a dashboard to show: its fills,
    // its positions, their equity, and what its strategies show of themselves. A dashboard reads; nothing here waits for it, nor for
    // Redis: a request past RedisPublisherConfig::max_pending is dropped, and that and a failure
    // are told to the reporter, each once until requests go and succeed again, never to the
    // trading.
    //
    // With `p` the prefix:
    //
    // - `p:fills`, a stream: each fill of every order, as it comes, as protocol/redis's
    //   encode() writes it, with the strategy that owns the order as `strategy`.
    // - `p:position:<instrument id>`, a hash: the position in it, valued at the price it would
    //   close at now (the bid for a long, the ask for a short, else the last trade), rewritten
    //   every RedisPublisherConfig::every; flat ones too, for as long as the robot runs.
    // - `p:positions`, a set: the instrument ids of those hashes.
    // - `p:equity`, a stream: every RedisPublisherConfig::every, for each currency the
    //   positions' profits are in, an entry of ts, currency, realized_pnl, unrealized_pnl,
    //   funding, commissions and pnl, their sum, which is what the positions have made since
    //   the robot started; not the account's balance, which the engines do not keep. unmarked
    //   counts the open positions left out of unrealized_pnl, as there was no price to value
    //   them at.
    // - `p:strategy:<strategy id>`, a hash: what the strategy shows of itself with
    //   Strategy::publish_value(), the latest value of each name, flags as 1 or 0, numbers as
    //   written; every RedisPublisherConfig::every, the names that changed since are written.
    // - `p:strategy:<strategy id>:values`, a stream, for charts: each time some changed, an
    //   entry of ts and the names that did, with their values.
    // - `p:strategies`, a set: the ids of the strategies that showed anything.
    // - `p:bars:<instrument id>`, a stream, for charts of the market: every
    //   RedisPublisherConfig::every something traded, the interval's trades as a Bar of the
    //   instrument and the interval, as "BTCUSDT-LINEAR.BYBIT-1-SECOND-LAST-INTERNAL".
    // - `p:quotes:<instrument id>`, a stream: every interval it was quoted, the last QuoteTick.
    // - `p:instruments`, a set: the ids of those streams. Of the trades and quotes the
    //   strategies subscribe to.
    // - `p:position:<instrument id>:history`, a stream, for charts of the position: each
    //   interval it changed or is open, an entry of ts and the position as its hash has it,
    //   its fields without a value left out.
    // - `p:meta`, a hash: RedisPublisherConfig::meta, what the run is, at once and each minute.
    //
    // What a strategy shows comes from the bus, after everything else that takes it there: a
    // value shown many times between two writes is written once, the latest.
    //
    // Positions are those the execution engine has, as fills and the venue's snapshots make
    // them, of every strategy. The positions and the equity wait until the first position is
    // known; prices come from the data engine's cache, so from what the strategies subscribe to.
    //
    // On the node's thread, the event loop's live: `node`, `client` and `reporter` must outlive
    // it. The client's handlers do not use the publisher, so either may go first.
    class RedisPublisher final {
    public:
        RedisPublisher(Node& node, const redis::RedisClient& client, Reporter& reporter, RedisPublisherConfig config = {});
        ~RedisPublisher();

        RedisPublisher(const RedisPublisher&) = delete;
        RedisPublisher& operator=(const RedisPublisher&) = delete;
        RedisPublisher(RedisPublisher&&) = delete;
        RedisPublisher& operator=(RedisPublisher&&) = delete;

        // Writes the positions and the equity now, as on stopping, besides every config.every.
        void publish();

        [[nodiscard]]
        const RedisPublisherStats& stats() const noexcept;

    private:
        struct Shared;

        // A position known, and whether a fill or the venue moved it since written.
        struct Known final {
            InstrumentId id;
            bool changed = false;
        };

        // The market of one instrument over the interval since written: its trades' prices and
        // volume, which make a bar of `bar_type`, and its last quote.
        struct Interval final {
            explicit Interval(const BarType& type) noexcept:
                bar_type(type) {}

            BarType bar_type; // which the bars refer to, so kept here
            std::optional<Price<>> open;
            std::optional<Price<>> high;
            std::optional<Price<>> low;
            std::optional<Price<>> close;
            std::optional<Quantity<>> volume;
            std::optional<QuoteTick> quote;
            bool quoted = false; // since written

            // Once written: the trades start again, and a quote is written again once one comes.
            void start_again() noexcept {
                open.reset();
                high.reset();
                low.reset();
                close.reset();
                volume.reset();
                quoted = false;
            }
        };

        // The latest of what a strategy showed of a name, and whether it changed since written.
        struct Shown final {
            std::string text;
            bool changed = false;
        };

        // What a strategy showed, by name.
        struct StrategyShown final {
            CStringMap<Shown> values;
            bool changed = false;
        };

        void on_event(const Order& order, const OrderEvent& event);
        void on_position(const Position& position);
        void on_value(const StrategyValue& value);
        void on_trade(const TradeTick& trade);
        void on_quote(const QuoteTick& quote);
        Interval& interval_of(const InstrumentId& instrument);

        // What publish() adds to its request, as of `now`: the meta when it is due, what changed
        // of what the strategies show and of the prices, and the positions with their equity.
        void add_meta(redis::RedisRequest& request, std::chrono::milliseconds now);
        void add_values(redis::RedisRequest& request, std::chrono::milliseconds now);
        void add_prices(redis::RedisRequest& request, std::chrono::milliseconds now);
        void add_positions(redis::RedisRequest& request, std::chrono::milliseconds now);

        // XADD's arguments after the key, before an entry's fields: "MAXLEN ~ <max_len> *", and
        // the entry's `ts`, if given.
        [[nodiscard]]
        std::vector<std::string> stream_entry(std::optional<std::chrono::milliseconds> ts = std::nullopt) const;
        void schedule();
        [[nodiscard]]
        std::optional<Price<>> mark(const Position& position) const;
        void send(redis::RedisRequest request);

        Node& _node;
        const redis::RedisClient& _client;
        RedisPublisherConfig _config;
        std::shared_ptr<Shared> _shared; // with the client's handlers, which may outlive the publisher

        std::string _fills_key;
        std::string _equity_key;
        std::string _positions_key;
        std::vector<Known> _positions;          // known, in the order first seen: few
        CStringMap<StrategyShown> _strategies;  // what each showed, by its id
        BarSpecification _bars;                 // of the interval, which each instrument's bars are made to
        CStringMap<Interval> _prices;           // of each instrument's market, by its id
        std::optional<std::chrono::milliseconds> _meta_written;

        ExecutionEngine::Listening _listening;
        Node::Bus::Subscription _values;
        Node::Bus::Subscription _trades;
        Node::Bus::Subscription _quotes;
        ClockTimer _timer;
    };
}
