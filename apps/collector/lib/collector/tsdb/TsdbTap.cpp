#include "collector/tsdb/TsdbTap.h"

#include <utility>
#include <vector>

#include "tsdb/table/TableSchemas.h"
#include "tsdb/table/TsdbTables.h"

namespace scoof::collector {
    TsdbTap::TsdbTap(tsdb::TsdbSink& sink, const std::span<const adapter::FeedData> data):
        _sink(sink),
        _trades(sink.table(tsdb::TsdbTable<TradeTick>::table)),
        _quotes(sink.table(tsdb::TsdbTable<QuoteTick>::table)),
        _books(sink.table(tsdb::BookRows::TABLE)),
        _funding(sink.table(tsdb::TsdbTable<FundingRate>::table)),
        _liquidations(sink.table(tsdb::TsdbTable<Liquidation>::table)) {
        std::vector<tsdb::TableSchema> tables;
        for (const adapter::FeedData kind: data) {
            switch (kind) {
                case adapter::FeedData::Trades:       tables.push_back(tsdb::table_schema<TradeTick>(_trades)); break;
                case adapter::FeedData::Quotes:       tables.push_back(tsdb::table_schema<QuoteTick>(_quotes)); break;
                case adapter::FeedData::Funding:      tables.push_back(tsdb::table_schema<FundingRate>(_funding)); break;
                case adapter::FeedData::Liquidations: tables.push_back(tsdb::table_schema<Liquidation>(_liquidations)); break;
                case adapter::FeedData::Book:
                    if (sink.config().book_depth > 0) {
                        tables.push_back(tsdb::book_table_schema(_books));
                    }
                    break;
                case adapter::FeedData::Bars: break; // not recorded
            }
        }
        _sink.make_tables(std::move(tables));
    }

    void TsdbTap::take(const TradeTick& trade) {
        _sink.write(_trades, trade);
    }

    void TsdbTap::take(const QuoteTick& quote) {
        _sink.write(_quotes, quote);
    }

    void TsdbTap::take(const OrderBookDeltas& book) {
        _sink.write_book(_books, book);
    }

    void TsdbTap::take(const FundingRate& funding) {
        _sink.write(_funding, funding);
    }

    void TsdbTap::take(const Liquidation& liquidation) {
        _sink.write(_liquidations, liquidation);
    }
}
