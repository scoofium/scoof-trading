#include "collector/tsdb/TsdbTap.h"

#include <vector>

#include "tsdb/ddl/CreateTable.h"
#include "tsdb/table/TsdbTables.h"

namespace scoof::collector {
    TsdbTap::TsdbTap(tsdb::TsdbSink& sink, const std::span<const adapter::FeedData> data):
        _sink(sink),
        _trades(sink.table(tsdb::TsdbTable<TradeTick>::table)),
        _quotes(sink.table(tsdb::TsdbTable<QuoteTick>::table)),
        _books(sink.table(tsdb::BookRows::TABLE)),
        _funding(sink.table(tsdb::TsdbTable<FundingRate>::table)),
        _liquidations(sink.table(tsdb::TsdbTable<Liquidation>::table)) {
        const auto& options = sink.config().tables;
        std::vector<std::string> statements;
        for (const adapter::FeedData kind: data) {
            switch (kind) {
                case adapter::FeedData::Trades:       statements.push_back(tsdb::create_table<TradeTick>(_trades, options)); break;
                case adapter::FeedData::Quotes:       statements.push_back(tsdb::create_table<QuoteTick>(_quotes, options)); break;
                case adapter::FeedData::Funding:      statements.push_back(tsdb::create_table<FundingRate>(_funding, options)); break;
                case adapter::FeedData::Liquidations: statements.push_back(tsdb::create_table<Liquidation>(_liquidations, options)); break;
                case adapter::FeedData::Book:
                    if (sink.config().book_depth > 0) {
                        statements.push_back(tsdb::create_book_table(_books, options));
                    }
                    break;
                case adapter::FeedData::Bars: break; // not recorded
            }
        }
        _sink.make_tables(std::move(statements));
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
