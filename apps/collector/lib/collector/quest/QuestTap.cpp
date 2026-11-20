#include "collector/quest/QuestTap.h"

#include <vector>

#include "quest/ddl/CreateTable.h"
#include "quest/table/QuestTables.h"

namespace scoof::collector {
    QuestTap::QuestTap(quest::QuestSink& sink, const std::span<const adapter::FeedData> data):
        _sink(sink),
        _trades(sink.table(quest::QuestTable<TradeTick>::table)),
        _quotes(sink.table(quest::QuestTable<QuoteTick>::table)),
        _books(sink.table(quest::BookRows::TABLE)),
        _funding(sink.table(quest::QuestTable<FundingRate>::table)),
        _liquidations(sink.table(quest::QuestTable<Liquidation>::table)) {
        const auto& options = sink.config().tables;
        std::vector<std::string> statements;
        for (const adapter::FeedData kind: data) {
            switch (kind) {
                case adapter::FeedData::Trades:       statements.push_back(quest::create_table<TradeTick>(_trades, options)); break;
                case adapter::FeedData::Quotes:       statements.push_back(quest::create_table<QuoteTick>(_quotes, options)); break;
                case adapter::FeedData::Funding:      statements.push_back(quest::create_table<FundingRate>(_funding, options)); break;
                case adapter::FeedData::Liquidations: statements.push_back(quest::create_table<Liquidation>(_liquidations, options)); break;
                case adapter::FeedData::Book:
                    if (sink.config().book_depth > 0) {
                        statements.push_back(quest::create_book_table(_books, options));
                    }
                    break;
                case adapter::FeedData::Bars: break; // not recorded
            }
        }
        _sink.make_tables(std::move(statements));
    }

    void QuestTap::take(const TradeTick& trade) {
        _sink.write(_trades, trade);
    }

    void QuestTap::take(const QuoteTick& quote) {
        _sink.write(_quotes, quote);
    }

    void QuestTap::take(const OrderBookDeltas& book) {
        _sink.write_book(_books, book);
    }

    void QuestTap::take(const FundingRate& funding) {
        _sink.write(_funding, funding);
    }

    void QuestTap::take(const Liquidation& liquidation) {
        _sink.write(_liquidations, liquidation);
    }
}
