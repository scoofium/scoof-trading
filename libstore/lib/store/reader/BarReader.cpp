#include "store/reader/BarReader.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <string_view>
#include <utility>

#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "store/StoreErrc.h"
#include "store/columns/InstrumentSource.h"
#include "store/details/ColumnList.h"
#include "store/details/CommonColumns.h"
#include "store/details/Fields.h"
#include "store/details/ParquetRows.h"
#include "store/details/RowHead.h"
#include "store/metadata/BarTypeMetadata.h"

namespace scoof::store {
    namespace {
        using details::ColumnKind;
        using details::ColumnList;
        using details::CommonColumns;

        // The finest scale taken from a file: a DECIMAL(18) column's, as ParquetWriter writes
        // them, which holds no more digits than a Fixed does.
        constexpr std::int32_t MAX_SCALE = 18;

        struct BarLayout final {
            ColumnList list;
            CommonColumns common;
            std::size_t bar_type = ColumnList::NONE;
            std::size_t open = ColumnList::NONE;
            std::size_t high = ColumnList::NONE;
            std::size_t low = ColumnList::NONE;
            std::size_t close = ColumnList::NONE;
            std::size_t volume = ColumnList::NONE;

            // A file of bars has no instrument column: every row is of the bar type's.
            BarLayout(const BarColumns& columns, const InstrumentSource& instrument):
                common(CommonColumns::add_to(list, instrument, columns.time)),
                bar_type(list.add(columns.bar_type, ColumnKind::text)),
                open(list.add(columns.open, ColumnKind::decimal)),
                high(list.add(columns.high, ColumnKind::decimal)),
                low(list.add(columns.low, ColumnKind::decimal)),
                close(list.add(columns.close, ColumnKind::decimal)),
                volume(list.add(columns.volume, ColumnKind::decimal)) {}
        };

        // Of every bar, as each row's instrument is that of its type.
        InstrumentSource instrument_of(const BarType& bar_type) {
            InstrumentSource source;
            source.id = bar_type.instrument_id();
            return source;
        }

        // The precision of the columns at `positions`, named `names`: the one given, else the
        // finest of their scales.
        [[nodiscard]]
        std::expected<FixedPrecision, StoreError> precision_of(const details::ParquetRows& rows, const std::optional<FixedPrecision> given,
                                                               const std::initializer_list<std::pair<std::size_t, std::string_view>> columns) {
            if (given) {
                return *given;
            }
            std::int32_t finest = 0;
            for (const auto& [position, name]: columns) {
                const auto scale = rows.decimal_scale(position);
                if (!scale) {
                    return std::unexpected(StoreError{StoreErrc::unsupported_column_type, std::format("column '{}' is not of decimals: give its precision", name)});
                }
                if (*scale < 0 || *scale > MAX_SCALE) {
                    return std::unexpected(StoreError{StoreErrc::unsupported_column_type, std::format("column '{}' has a scale of {}, beyond 0 to {}", name, *scale, MAX_SCALE)});
                }
                finest = std::max(finest, *scale);
            }
            return static_cast<FixedPrecision>(finest);
        }
    }

    std::expected<BarReader, StoreError> BarReader::open(const std::filesystem::path& path, const BarColumns& columns, const BarType& bar_type) {
        const InstrumentSource instrument = instrument_of(bar_type);
        BarLayout layout(columns, instrument);
        auto rows = details::ParquetRows::open(path, std::move(layout.list.names), layout.list.kinds);
        if (!rows) {
            return std::unexpected(std::move(rows.error()));
        }
        // A file that says what bars it holds, as the downloader's do, is refused at once if
        // they are not the caller's, rather than at its first row; one of no rows too.
        const auto written = read_bar_type(path);
        if (!written) {
            return std::unexpected(written.error());
        }
        if (*written && **written != bar_type) {
            return std::unexpected(StoreError{StoreErrc::invalid_value,
                                              std::format("{}: of {} bars by its {}, not {}", path.string(), (*written)->to_string(), BAR_TYPE_METADATA_KEY, bar_type.to_string())});
        }
        const auto prices = precision_of(**rows, columns.price_precision,
                                         {{layout.open, columns.open}, {layout.high, columns.high}, {layout.low, columns.low}, {layout.close, columns.close}});
        if (!prices) {
            return std::unexpected(prices.error());
        }
        const auto sizes = precision_of(**rows, columns.size_precision, {{layout.volume, columns.volume}});
        if (!sizes) {
            return std::unexpected(sizes.error());
        }
        const Positions at{
            .ts_venue = layout.common.ts_venue,
            .ts_local = layout.common.ts_local,
            .bar_type = layout.bar_type,
            .open = layout.open,
            .high = layout.high,
            .low = layout.low,
            .close = layout.close,
            .volume = layout.volume,
        };
        return BarReader(std::move(*rows), columns, bar_type, at, *prices, *sizes);
    }

    BarReader::BarReader(std::unique_ptr<details::ParquetRows> rows, const BarColumns& columns, const BarType& bar_type, const Positions at, const FixedPrecision price_precision,
                         const FixedPrecision size_precision):
        _rows(std::move(rows)),
        _bar_type(&bar_type),
        _bar_type_text(bar_type.to_string()),
        _at(at),
        _columns(columns),
        _price_precision(price_precision),
        _size_precision(size_precision) {}

    BarReader::BarReader(BarReader&&) noexcept = default;
    BarReader& BarReader::operator=(BarReader&&) noexcept = default;
    BarReader::~BarReader() = default;

    std::optional<Bar> BarReader::next() {
        if (_error || !_rows) {
            return std::nullopt;
        }
        auto fail = [this](StoreError error) -> std::optional<Bar> {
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

        const CommonColumns common{.ts_venue = _at.ts_venue, .ts_local = _at.ts_local, .instrument = ColumnList::NONE};
        const auto head = details::RowHead::read(*_rows, common, instrument_of(*_bar_type), _columns.time, _last_event);
        if (!head) {
            return fail(head.error());
        }
        if (_at.bar_type != ColumnList::NONE) {
            const auto text = _rows->text(_at.bar_type);
            if (!text) {
                return fail(text.error());
            }
            if (*text != _bar_type_text) {
                return fail(_rows->error_at(_at.bar_type, StoreErrc::invalid_value, std::format("'{}' is not {}", *text, _bar_type_text)));
            }
        }
        const auto open = details::fixed_at<Price>(*_rows, _at.open, _price_precision);
        if (!open) {
            return fail(open.error());
        }
        const auto high = details::fixed_at<Price>(*_rows, _at.high, _price_precision);
        if (!high) {
            return fail(high.error());
        }
        const auto low = details::fixed_at<Price>(*_rows, _at.low, _price_precision);
        if (!low) {
            return fail(low.error());
        }
        const auto close = details::fixed_at<Price>(*_rows, _at.close, _price_precision);
        if (!close) {
            return fail(close.error());
        }
        const auto volume = details::fixed_at<Quantity>(*_rows, _at.volume, _size_precision);
        if (!volume) {
            return fail(volume.error());
        }
        auto bar = Bar::from(*_bar_type, *open, *high, *low, *close, *volume, head->ts_venue, head->ts_local);
        if (!bar) {
            return fail(_rows->error_at(_at.high, StoreErrc::invalid_value, std::format("a high of {} and a low of {} do not bound an open of {} and a close of {}", *high, *low, *open, *close)));
        }

        _last_event = head->ts_venue.since_epoch();
        ++_count;
        return bar;
    }
}
