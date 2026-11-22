#pragma once

#include <optional>
#include <string>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ClockTimer.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "robot/Robot.h"
#include "robot/tsdb/TsdbWriterConfig.h"
#include "tsdb/sink/TsdbSink.h"
#include "tsdb/table/TableSchema.h"

namespace scoof::robot {
    // Writes what the robot sees and does to a time-series database, through a TsdbSink, whose
    // tables it makes:
    //
    // - the market data the strategies take, as they take it: trades, quotes, bars, funding
    //   rates and liquidations, a row each, and each instrument's book after every update;
    //   unless TsdbWriterConfig::market is off, the positions still valued at the market;
    // - every order after each of its events, of every strategy, and each fill;
    // - every position each time a fill or the venue moves it, and every
    //   TsdbWriterConfig::positions_every, valued at the price it would close at now, from the
    //   data engine's cache.
    //
    // On the node's thread, the event loop's live, which must be the sink's home: `node` and
    // `sink` must outlive it.
    class TsdbWriter final {
    public:
        TsdbWriter(Node& node, tsdb::TsdbSink& sink, TsdbWriterConfig config = {});

        TsdbWriter(const TsdbWriter&) = delete;
        TsdbWriter& operator=(const TsdbWriter&) = delete;
        TsdbWriter(TsdbWriter&&) = delete;
        TsdbWriter& operator=(TsdbWriter&&) = delete;

        // Writes every position known now, then flushes the sink: as on stopping.
        void finish();

        // Each table it writes, of the sink's prefixed names: what it has the sink make. Of the
        // market only if its config says so.
        [[nodiscard]]
        std::vector<tsdb::TableSchema> tables() const;

    private:
        void subscribe_market();
        void on_event(const Order& order, const OrderEvent& event);
        void on_position(const Position& position);
        void write_position(const Position& position);
        void write_positions();

        // The price `position` would close at now, from the latest quote, else the last trade.
        [[nodiscard]]
        std::optional<Price> mark(const Position& position) const;

        void schedule_positions();

        Node& _node;
        tsdb::TsdbSink& _sink;
        TsdbWriterConfig _config;

        // Each type's table, prefixed.
        std::string _trades;
        std::string _quotes;
        std::string _bars;
        std::string _books;
        std::string _funding;
        std::string _liquidations;
        std::string _fills;
        std::string _orders;
        std::string _positions;

        std::vector<InstrumentId> _known; // the positions seen, in the order first seen: few

        ExecutionEngine::Listening _listening;
        Node::Bus::Subscription _trade_sub;
        Node::Bus::Subscription _quote_sub;
        Node::Bus::Subscription _bar_sub;
        Node::Bus::Subscription _book_sub;
        Node::Bus::Subscription _funding_sub;
        Node::Bus::Subscription _liquidation_sub;
        ClockTimer _positions_timer;
    };
}
