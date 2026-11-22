#include "robot/tsdb/TsdbWriter.h"

#include <algorithm>
#include <format>
#include <string>
#include <limits>
#include <string_view>
#include <utility>
#include <variant>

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
#include "tsdb/table/TableSchemas.h"
#include "tsdb/table/TsdbTables.h"

namespace scoof::robot {
    namespace {
        // After all else that takes the market on the bus: the strategies first.
        constexpr int LAST = std::numeric_limits<int>::min();

        template<typename T>
        [[nodiscard]]
        std::string all_of() {
            return std::format("data.{}.*", DataTraits<T>::name);
        }
    }

    TsdbWriter::TsdbWriter(Node& node, tsdb::TsdbSink& sink, TsdbWriterConfig config):
        _node(node),
        _sink(sink),
        _config(config),
        _trades(sink.table(tsdb::TsdbTable<TradeTick>::table)),
        _quotes(sink.table(tsdb::TsdbTable<QuoteTick>::table)),
        _bars(sink.table(tsdb::TsdbTable<Bar>::table)),
        _books(sink.table(tsdb::BookRows::TABLE)),
        _funding(sink.table(tsdb::TsdbTable<FundingRate>::table)),
        _liquidations(sink.table(tsdb::TsdbTable<Liquidation>::table)),
        _fills(sink.table(tsdb::TsdbTable<OrderFilled>::table)),
        _orders(sink.table(tsdb::TsdbTable<Order>::table)),
        _positions(sink.table(tsdb::TsdbTable<MarkedPosition>::table)) {
        _sink.make_tables(tables());
        _listening = _node.execution().listen_all({
            .on_event = [this](const Order& order, const OrderEvent& event) { on_event(order, event); },
            .on_position = [this](const Position& position) { on_position(position); },
        });
        if (_config.market) {
            subscribe_market();
        }
        schedule_positions();
    }

    void TsdbWriter::subscribe_market() {
        auto& bus = _node.bus();
        _trade_sub = bus.template subscribe<TradeTick>(all_of<TradeTick>(), [this](const TradeTick& trade) { _sink.write(_trades, trade); }, LAST);
        _quote_sub = bus.template subscribe<QuoteTick>(all_of<QuoteTick>(), [this](const QuoteTick& quote) { _sink.write(_quotes, quote); }, LAST);
        _bar_sub = bus.template subscribe<Bar>(all_of<Bar>(), [this](const Bar& bar) { _sink.write(_bars, bar); }, LAST);
        _funding_sub = bus.template subscribe<FundingRate>(all_of<FundingRate>(), [this](const FundingRate& funding) { _sink.write(_funding, funding); }, LAST);
        _liquidation_sub =
            bus.template subscribe<Liquidation>(all_of<Liquidation>(), [this](const Liquidation& liquidation) { _sink.write(_liquidations, liquidation); }, LAST);
        if (_sink.config().book_depth > 0) {
            _book_sub = bus.template subscribe<OrderBookDeltas>(all_of<OrderBookDeltas>(), [this](const OrderBookDeltas& deltas) { _sink.write_book(_books, deltas); }, LAST);
        }
    }

    std::vector<tsdb::TableSchema> TsdbWriter::tables() const {
        std::vector<tsdb::TableSchema> tables{
            tsdb::table_schema<OrderFilled>(_fills),
            tsdb::table_schema<Order>(_orders),
            tsdb::table_schema<MarkedPosition>(_positions),
        };
        if (!_config.market) {
            return tables;
        }
        tables.push_back(tsdb::table_schema<TradeTick>(_trades));
        tables.push_back(tsdb::table_schema<QuoteTick>(_quotes));
        tables.push_back(tsdb::table_schema<Bar>(_bars));
        tables.push_back(tsdb::table_schema<FundingRate>(_funding));
        tables.push_back(tsdb::table_schema<Liquidation>(_liquidations));
        if (_sink.config().book_depth > 0) {
            tables.push_back(tsdb::book_table_schema(_books));
        }
        return tables;
    }

    void TsdbWriter::on_event(const Order& order, const OrderEvent& event) {
        _sink.write(_orders, order);
        if (const auto* fill = std::get_if<OrderFilled>(&event)) {
            _sink.write(_fills, *fill);
        }
    }

    void TsdbWriter::on_position(const Position& position) {
        if (!std::ranges::contains(_known, position.instrument_id())) {
            _known.push_back(position.instrument_id());
        }
        write_position(position);
    }

    std::optional<Price> TsdbWriter::mark(const Position& position) const {
        const std::string_view key = position.instrument_id().value();
        if (const QuoteTick* quote = _node.data().template last<QuoteTick>(key)) {
            return closing_price(position.side(), *quote);
        }
        if (const TradeTick* trade = _node.data().template last<TradeTick>(key)) {
            return trade->price();
        }
        return std::nullopt;
    }

    void TsdbWriter::write_position(const Position& position) {
        _sink.write(_positions, MarkedPosition(position, mark(position), _node.clock().now()));
    }

    void TsdbWriter::write_positions() {
        for (const InstrumentId& id: _known) {
            if (const Position* position = _node.execution().position(id)) {
                write_position(*position);
            }
        }
    }

    void TsdbWriter::finish() {
        write_positions();
        _sink.flush();
    }

    void TsdbWriter::schedule_positions() {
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
