#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpClient.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ClockTimer.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "output/report/Reporter.h"
#include "quest/book/BookRows.h"
#include "quest/error/QuestError.h"
#include "robot/Robot.h"
#include "robot/quest/IlpFailures.h"
#include "robot/quest/QuestWriterConfig.h"
#include "robot/quest/QuestWriterStats.h"

namespace scoof::robot {
    // Writes what the robot sees and does to QuestDB, as libquest's lines, through an IlpClient:
    //
    // - the market data the strategies take, as they take it: trades, quotes, bars, funding
    //   rates and liquidations, a row each, and each instrument's book after every update, its
    //   top QuestWriterConfig::book_depth levels;
    // - every order after each of its events, of every strategy, and each fill;
    // - every position each time a fill or the venue moves it, and every
    //   QuestWriterConfig::positions_every, valued at the price it would close at now, from the
    //   data engine's cache.
    //
    // Lines are kept in a buffer and handed to the client every QuestWriterConfig::flush_every,
    // or once it holds max_buffer_bytes, but only once tables_ready() says the tables are made:
    // QuestDB would make those of lines it has no table for itself, of other types. Until then,
    // a buffer grown past its largest is dropped.
    //
    // Nothing here waits for QuestDB: the client sends from a thread of its own, and drops what
    // it has no room for. What fails, and what is dropped, is told to the reporter once, until
    // lines go and are taken again; each refused line is counted, the first told.
    //
    // On the node's thread, the event loop's live: `node`, `client`, `failures` and `reporter`
    // must outlive it.
    class QuestWriter final {
    public:
        QuestWriter(Node& node, const ilp::IlpClient& client, IlpFailures& failures, output::Reporter& reporter, QuestWriterConfig config = {});

        QuestWriter(const QuestWriter&) = delete;
        QuestWriter& operator=(const QuestWriter&) = delete;
        QuestWriter(QuestWriter&&) = delete;
        QuestWriter& operator=(QuestWriter&&) = delete;

        // The tables are made: lines may go from now on, those kept first.
        void tables_ready();

        // Hands the buffer to the client now, if the tables are made, and reports what the
        // client told of failing; besides every flush_every.
        void flush();

        // Writes every position known now, then flushes: as on stopping.
        void finish();

        [[nodiscard]]
        const QuestWriterStats& stats() const noexcept {
            return _stats;
        }

        // The CREATE TABLE of each table it writes, of the prefixed names, as its config says.
        [[nodiscard]]
        std::vector<std::string> create_tables() const;

    private:
        template<typename T>
        void write(const std::string& table, const T& item);
        void refused(const quest::QuestError& error);

        void on_event(const Order& order, const OrderEvent& event);
        void on_position(const Position& position);
        void on_book(const OrderBookDeltas& deltas);
        void write_position(const Position& position);
        void write_positions();

        // The price `position` would close at now, from the latest quote, else the last trade.
        [[nodiscard]]
        std::optional<Price> mark(const Position& position) const;

        void report_failures();
        void schedule_flush();
        void schedule_positions();

        Node& _node;
        const ilp::IlpClient& _client;
        IlpFailures& _failures;
        output::Reporter& _reporter;
        QuestWriterConfig _config;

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

        ilp::IlpBuffer _buffer;
        quest::BookRows _book_rows;
        std::vector<InstrumentId> _known; // the positions seen, in the order first seen: few
        QuestWriterStats _stats;
        bool _ready{false};

        // What was told, so that it is told once until it ends.
        bool _failing{false};
        std::size_t _sent_when_failing{0}; // the client's rows sent, when it failed
        bool _dropping{false};
        bool _refusal_told{false};
        bool _unready_told{false};

        ExecutionEngine::Listening _listening;
        Node::Bus::Subscription _trade_sub;
        Node::Bus::Subscription _quote_sub;
        Node::Bus::Subscription _bar_sub;
        Node::Bus::Subscription _book_sub;
        Node::Bus::Subscription _funding_sub;
        Node::Bus::Subscription _liquidation_sub;
        ClockTimer _flush_timer;
        ClockTimer _positions_timer;
    };
}
