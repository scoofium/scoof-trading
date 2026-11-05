#include "store/reader/FundingReader.h"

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

        struct FundingLayout final {
            ColumnList list;
            CommonColumns common;
            std::size_t rate = ColumnList::NONE;
            std::size_t funding_time = ColumnList::NONE;
            std::size_t mark_price = ColumnList::NONE;

            explicit FundingLayout(const FundingColumns& columns):
                common(CommonColumns::add_to(list, columns.instrument, columns.time)),
                rate(list.add(columns.rate, ColumnKind::decimal)),
                funding_time(list.add(columns.funding_time, ColumnKind::time)),
                mark_price(list.add(columns.mark_price, ColumnKind::decimal)) {}
        };
    }

    std::expected<FundingReader, StoreError> FundingReader::open(const std::filesystem::path& path, const FundingColumns& columns) {
        FundingLayout layout(columns);
        auto rows = details::ParquetRows::open(path, std::move(layout.list.names), layout.list.kinds);
        if (!rows) {
            return std::unexpected(std::move(rows.error()));
        }
        const Positions at{
            .ts_venue = layout.common.ts_venue,
            .ts_local = layout.common.ts_local,
            .instrument = layout.common.instrument,
            .rate = layout.rate,
            .funding_time = layout.funding_time,
            .mark_price = layout.mark_price,
        };
        return FundingReader(std::move(*rows), columns, at);
    }

    FundingReader::FundingReader(std::unique_ptr<details::ParquetRows> rows, const FundingColumns& columns, const Positions at):
        _rows(std::move(rows)),
        _at(at),
        _columns(columns) {}

    FundingReader::FundingReader(FundingReader&&) noexcept = default;
    FundingReader& FundingReader::operator=(FundingReader&&) noexcept = default;
    FundingReader::~FundingReader() = default;

    std::optional<FundingRate> FundingReader::next() {
        if (_error || !_rows) {
            return std::nullopt;
        }
        auto fail = [this](StoreError error) -> std::optional<FundingRate> {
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
        const auto rate = details::fixed_at<Rate<>>(*_rows, _at.rate, _columns.rate_precision);
        if (!rate) {
            return fail(rate.error());
        }
        auto funding_time = _at.funding_time == ColumnList::NONE ? std::expected<std::chrono::milliseconds, StoreError>(head->ts_venue.since_epoch())
                                                                 : _rows->time(_at.funding_time, _columns.funding_time_unit);
        if (!funding_time) {
            return fail(funding_time.error());
        }
        std::optional<Price<>> mark;
        if (_at.mark_price != ColumnList::NONE && !_rows->is_null(_at.mark_price)) {
            const auto text = _rows->decimal_text(_at.mark_price);
            if (!text) {
                return fail(text.error());
            }
            if (!text->empty()) {
                const auto price = details::fixed_at<Price<>>(*_rows, _at.mark_price, _columns.price_precision);
                if (!price) {
                    return fail(price.error());
                }
                mark = *price;
            }
        }

        _last_event = head->ts_venue.since_epoch();
        ++_count;
        return FundingRate(head->instrument, *rate, *funding_time, mark, head->ts_venue, head->ts_local);
    }
}
