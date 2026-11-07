#include "store/reader/QuoteReader.h"

#include <format>
#include <utility>

#include "store/details/ColumnList.h"
#include "store/details/CommonColumns.h"
#include "store/details/Fields.h"
#include "store/details/ParquetRows.h"
#include "store/details/RowHead.h"

namespace scoof::store {
    namespace {
        using details::ColumnKind;
        using details::ColumnList;
        using details::CommonColumns;

        struct QuoteLayout final {
            ColumnList list;
            CommonColumns common;
            std::size_t bid_price = ColumnList::NONE;
            std::size_t ask_price = ColumnList::NONE;
            std::size_t bid_size = ColumnList::NONE;
            std::size_t ask_size = ColumnList::NONE;

            explicit QuoteLayout(const QuoteColumns& columns):
                common(CommonColumns::add_to(list, columns.instrument, columns.time)),
                bid_price(list.add(columns.bid_price, ColumnKind::decimal)),
                ask_price(list.add(columns.ask_price, ColumnKind::decimal)),
                bid_size(list.add(columns.bid_size, ColumnKind::decimal)),
                ask_size(list.add(columns.ask_size, ColumnKind::decimal)) {}
        };
    }

    std::expected<QuoteReader, StoreError> QuoteReader::open(const std::filesystem::path& path, const QuoteColumns& columns) {
        QuoteLayout layout(columns);
        auto rows = details::ParquetRows::open(path, std::move(layout.list.names), layout.list.kinds);
        if (!rows) {
            return std::unexpected(std::move(rows.error()));
        }
        const Positions at{
            .ts_venue = layout.common.ts_venue,
            .ts_local = layout.common.ts_local,
            .instrument = layout.common.instrument,
            .bid_price = layout.bid_price,
            .ask_price = layout.ask_price,
            .bid_size = layout.bid_size,
            .ask_size = layout.ask_size,
        };
        return QuoteReader(std::move(*rows), columns, at);
    }

    QuoteReader::QuoteReader(std::unique_ptr<details::ParquetRows> rows, const QuoteColumns& columns, const Positions at):
        _rows(std::move(rows)),
        _at(at),
        _columns(columns) {}

    QuoteReader::QuoteReader(QuoteReader&&) noexcept = default;
    QuoteReader& QuoteReader::operator=(QuoteReader&&) noexcept = default;
    QuoteReader::~QuoteReader() = default;

    std::optional<QuoteTick> QuoteReader::next() {
        if (_error || !_rows) {
            return std::nullopt;
        }
        auto fail = [this](StoreError error) -> std::optional<QuoteTick> {
            _error = std::move(error);
            return std::nullopt;
        };

        const auto more = _rows->advance();
        if (!more) {
            return fail(more.error());
        }
        if (!*more) {
            _rows.reset();
            return std::nullopt;
        }

        const CommonColumns common{.ts_venue = _at.ts_venue, .ts_local = _at.ts_local, .instrument = _at.instrument};
        const auto head = details::RowHead::read(*_rows, common, _columns.instrument, _columns.time, _last_event);
        if (!head) {
            return fail(head.error());
        }
        const auto bid = details::fixed_at<Price<>>(*_rows, _at.bid_price, _columns.price_precision);
        if (!bid) {
            return fail(bid.error());
        }
        const auto ask = details::fixed_at<Price<>>(*_rows, _at.ask_price, _columns.price_precision);
        if (!ask) {
            return fail(ask.error());
        }
        const auto bid_size = details::fixed_at<Quantity<>>(*_rows, _at.bid_size, _columns.size_precision);
        if (!bid_size) {
            return fail(bid_size.error());
        }
        const auto ask_size = details::fixed_at<Quantity<>>(*_rows, _at.ask_size, _columns.size_precision);
        if (!ask_size) {
            return fail(ask_size.error());
        }

        // Each is at the columns' precision, so only a crossed quote is refused.
        auto quote = QuoteTick::from(head->instrument, *bid, *ask, *bid_size, *ask_size, head->ts_venue, head->ts_local);
        if (!quote) {
            return fail(_rows->error_at(_at.ask_price, StoreErrc::invalid_value, std::format("the ask {} is below the bid {}", *ask, *bid)));
        }

        _last_event = head->ts_venue.since_epoch();
        ++_count;
        return quote;
    }
}
