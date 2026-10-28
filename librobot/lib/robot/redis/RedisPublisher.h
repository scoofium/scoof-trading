#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "connect/redis/RedisClient.h"
#include "connect/redis/message/RedisRequest.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ClockTimer.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/position/Position.h"
#include "robot/Robot.h"
#include "robot/redis/RedisPublisherConfig.h"
#include "robot/redis/RedisPublisherStats.h"
#include "robot/report/Reporter.h"

namespace scoof::robot {
    // Writes what the robot's trading comes to into Redis, for a dashboard to show: its fills,
    // its positions, and their equity. A dashboard reads; nothing here waits for it, nor for
    // Redis: a request past RedisPublisherConfig::max_pending is dropped, and a failure is
    // told to the reporter, once until requests succeed again, never to the trading.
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

        void on_event(const Order& order, const OrderEvent& event);
        void on_position(const Position& position);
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
        std::vector<InstrumentId> _instruments; // of the positions known, in the order first seen: few

        ExecutionEngine::Listening _listening;
        ClockTimer _timer;
    };
}
