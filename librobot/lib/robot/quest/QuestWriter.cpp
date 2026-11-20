#include "robot/quest/QuestWriter.h"

#include <algorithm>
#include <format>
#include <limits>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

#include "connect/ilp/error/IlpErrc.h"
#include "model/DataTraits.h"
#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/ClosingPrice.h"
#include "model/position/MarkedPosition.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "quest/ddl/CreateTable.h"
#include "quest/row/RowWriter.h"
#include "quest/table/QuestTables.h"

namespace scoof::robot {
    namespace {
        // After all else that takes the market on the bus: the strategies first.
        constexpr int LAST = std::numeric_limits<int>::min();

        template<typename T>
        [[nodiscard]]
        std::string all_of() {
            return std::format("data.{}.*", DataTraits<T>::name);
        }

        template<typename T>
        [[nodiscard]]
        std::string table_of(const std::string_view prefix) {
            return std::string(prefix) + std::string(quest::QuestTable<T>::table);
        }
    }

    QuestWriter::QuestWriter(Node& node, const ilp::IlpClient& client, IlpFailures& failures, output::Reporter& reporter, QuestWriterConfig config):
        _node(node),
        _client(client),
        _failures(failures),
        _reporter(reporter),
        _config(std::move(config)),
        _trades(table_of<TradeTick>(_config.table_prefix)),
        _quotes(table_of<QuoteTick>(_config.table_prefix)),
        _bars(table_of<Bar>(_config.table_prefix)),
        _books(_config.table_prefix + std::string(quest::BookRows::TABLE)),
        _funding(table_of<FundingRate>(_config.table_prefix)),
        _liquidations(table_of<Liquidation>(_config.table_prefix)),
        _fills(table_of<OrderFilled>(_config.table_prefix)),
        _orders(table_of<Order>(_config.table_prefix)),
        _positions(table_of<MarkedPosition>(_config.table_prefix)),
        _buffer(client.buffer()),
        _book_rows(_config.book_depth) {
        _listening = _node.execution().listen_all({
            .on_event = [this](const Order& order, const OrderEvent& event) { on_event(order, event); },
            .on_position = [this](const Position& position) { on_position(position); },
        });
        auto& bus = _node.bus();
        _trade_sub = bus.template subscribe<TradeTick>(all_of<TradeTick>(), [this](const TradeTick& trade) { write(_trades, trade); }, LAST);
        _quote_sub = bus.template subscribe<QuoteTick>(all_of<QuoteTick>(), [this](const QuoteTick& quote) { write(_quotes, quote); }, LAST);
        _bar_sub = bus.template subscribe<Bar>(all_of<Bar>(), [this](const Bar& bar) { write(_bars, bar); }, LAST);
        _funding_sub = bus.template subscribe<FundingRate>(all_of<FundingRate>(), [this](const FundingRate& funding) { write(_funding, funding); }, LAST);
        _liquidation_sub = bus.template subscribe<Liquidation>(all_of<Liquidation>(), [this](const Liquidation& liquidation) { write(_liquidations, liquidation); }, LAST);
        if (_config.book_depth > 0) {
            _book_sub = bus.template subscribe<OrderBookDeltas>(all_of<OrderBookDeltas>(), [this](const OrderBookDeltas& deltas) { on_book(deltas); }, LAST);
        }
        schedule_flush();
        schedule_positions();
    }

    std::vector<std::string> QuestWriter::create_tables() const {
        const auto& options = _config.tables;
        std::vector<std::string> statements{
            quest::create_table<TradeTick>(_trades, options),       quest::create_table<QuoteTick>(_quotes, options),
            quest::create_table<Bar>(_bars, options),               quest::create_table<FundingRate>(_funding, options),
            quest::create_table<Liquidation>(_liquidations, options), quest::create_table<OrderFilled>(_fills, options),
            quest::create_table<Order>(_orders, options),           quest::create_table<MarkedPosition>(_positions, options),
        };
        if (_config.book_depth > 0) {
            statements.push_back(quest::create_book_table(_books, options));
        }
        return statements;
    }

    template<typename T>
    void QuestWriter::write(const std::string& table, const T& item) {
        if (const auto written = quest::write_row(_buffer, table, item); !written) {
            return refused(written.error());
        }
        ++_stats.rows_written;
        if (_buffer.size() >= _config.max_buffer_bytes) {
            flush();
        }
    }

    void QuestWriter::refused(const quest::QuestError& error) {
        ++_stats.rows_refused;
        if (!_refusal_told) {
            _refusal_told = true;
            _reporter.error("questdb: a line refused, and others like it counted: {}: {}", to_string(error.errc), error.detail);
        }
    }

    void QuestWriter::on_event(const Order& order, const OrderEvent& event) {
        write(_orders, order);
        if (const auto* fill = std::get_if<OrderFilled>(&event)) {
            write(_fills, *fill);
        }
    }

    void QuestWriter::on_position(const Position& position) {
        if (!std::ranges::contains(_known, position.instrument_id())) {
            _known.push_back(position.instrument_id());
        }
        write_position(position);
    }

    void QuestWriter::on_book(const OrderBookDeltas& deltas) {
        const auto written = _book_rows.write(_buffer, _books, deltas);
        if (!written) {
            if (written.error().errc == quest::QuestErrc::book_refused) {
                // A book that missed an update is not known until its next snapshot.
                ++_stats.books_refused;
                _book_rows.forget(deltas.instrument_id());
                return;
            }
            return refused(written.error());
        }
        if (*written) {
            ++_stats.rows_written;
            if (_buffer.size() >= _config.max_buffer_bytes) {
                flush();
            }
        }
    }

    std::optional<Price> QuestWriter::mark(const Position& position) const {
        const std::string_view key = position.instrument_id().value();
        if (const QuoteTick* quote = _node.data().template last<QuoteTick>(key)) {
            return closing_price(position.side(), *quote);
        }
        if (const TradeTick* trade = _node.data().template last<TradeTick>(key)) {
            return trade->price();
        }
        return std::nullopt;
    }

    void QuestWriter::write_position(const Position& position) {
        write(_positions, MarkedPosition(position, mark(position), _node.clock().now()));
    }

    void QuestWriter::write_positions() {
        for (const InstrumentId& id: _known) {
            if (const Position* position = _node.execution().position(id)) {
                write_position(*position);
            }
        }
    }

    void QuestWriter::tables_ready() {
        _ready = true;
        flush();
    }

    void QuestWriter::flush() {
        report_failures();
        if (_buffer.empty()) {
            return;
        }
        if (!_ready) {
            if (_buffer.size() >= _config.max_buffer_bytes) {
                _stats.rows_dropped += _buffer.rows();
                _buffer.clear();
                if (!_unready_told) {
                    _unready_told = true;
                    _reporter.error("questdb: the tables are not made yet; dropping lines meanwhile");
                }
            }
            return;
        }

        const auto rows = _buffer.rows();
        const auto sent = _client.send(std::exchange(_buffer, _client.buffer()));
        if (sent) {
            if (_dropping) {
                _dropping = false;
                _reporter.info("questdb: sending again");
            }
            return;
        }
        if (sent.error() == ilp::errc::queue_full) {
            _stats.rows_dropped += rows;
            if (!_dropping) {
                _dropping = true;
                _reporter.error("questdb: too much waiting to be sent; dropping lines until it goes");
            }
        }
        // Closed: the robot is stopping, and nothing more goes.
    }

    void QuestWriter::report_failures() {
        if (auto failed = _failures.take()) {
            const auto& [failure, count] = *failed;
            if (!_failing) {
                _failing = true;
                _sent_when_failing = _client.stats().rows_sent;
                const auto detail = failure.message.empty() ? failure.cause.message() : failure.message;
                _reporter.error("questdb: {} batch(es) of lines lost, {}: {}", count, failure.error.message(), detail);
            }
            return;
        }
        if (_failing && _client.stats().rows_sent > _sent_when_failing) {
            _failing = false;
            _reporter.info("questdb: lines taken again");
        }
    }

    void QuestWriter::finish() {
        write_positions();
        flush();
    }

    void QuestWriter::schedule_flush() {
        if (_config.flush_every.count() <= 0) {
            return;
        }
        Clock& clock = _node.clock();
        _flush_timer = clock.at(clock.now() + _config.flush_every, [this] {
            flush();
            schedule_flush();
        });
    }

    void QuestWriter::schedule_positions() {
        if (_config.positions_every.count() <= 0) {
            return;
        }
        Clock& clock = _node.clock();
        _positions_timer = clock.at(clock.now() + _config.positions_every, [this] {
            write_positions();
            schedule_positions();
        });
    }
}
