#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "decimal/FixedValue.h"
#include "domain/InstrumentId.h"
#include "store/Columns.h"
#include "store/StoreError.h"
#include "store/details/ParquetRows.h"

namespace scoof::store::details {
    // The columns a reader reads, in the order ParquetRows takes them and names them by.
    struct ColumnList final {
        static constexpr std::size_t NONE = static_cast<std::size_t>(-1);

        std::vector<std::string> names;
        std::vector<ColumnKind> kinds;

        std::size_t add(std::string name, const ColumnKind kind) {
            names.push_back(std::move(name));
            kinds.push_back(kind);
            return names.size() - 1;
        }

        std::size_t add(const std::optional<std::string>& name, const ColumnKind kind) {
            return name ? add(*name, kind) : NONE;
        }
    };

    // The columns of the instrument and the times, which every kind of row has.
    struct CommonColumns final {
        std::size_t ts_event = ColumnList::NONE;
        std::size_t ts_init = ColumnList::NONE;
        std::size_t instrument = ColumnList::NONE;

        static CommonColumns add_to(ColumnList& list, const InstrumentSource& instrument, const TimeColumns& time) {
            CommonColumns common;
            common.ts_event = list.add(time.ts_event, ColumnKind::time);
            common.ts_init = list.add(time.ts_init, ColumnKind::time);
            if (!instrument.id) {
                common.instrument = list.add(instrument.column, ColumnKind::text);
            }
            return common;
        }
    };

    // The current row's instrument, times and the time it is replayed at, checked to be no
    // earlier than `last_event`'s.
    struct RowHead final {
        InstrumentId instrument;
        std::chrono::milliseconds ts_event;
        std::chrono::milliseconds ts_init;

        static std::expected<RowHead, StoreError> read(const ParquetRows& rows, const CommonColumns& columns, const InstrumentSource& instrument, const TimeColumns& time,
                                                       const std::chrono::milliseconds last_event) {
            const auto ts_event = rows.time(columns.ts_event, time.ts_event_unit);
            if (!ts_event) {
                return std::unexpected(ts_event.error());
            }
            if (*ts_event < last_event) {
                return std::unexpected(rows.error_at(columns.ts_event, StoreErrc::time_went_backwards, std::format("{} after {}", *ts_event, last_event)));
            }
            auto ts_init = columns.ts_init == ColumnList::NONE ? ts_event : rows.time(columns.ts_init, time.ts_init_unit);
            if (!ts_init) {
                return std::unexpected(ts_init.error());
            }
            if (instrument.id) {
                return RowHead{*instrument.id, *ts_event, *ts_init};
            }
            const auto text = rows.text(columns.instrument);
            if (!text) {
                return std::unexpected(text.error());
            }
            const auto id = instrument.venue ? InstrumentId::from(*text, *instrument.venue) : InstrumentId::from(*text);
            if (!id) {
                return std::unexpected(rows.error_at(columns.instrument, StoreErrc::invalid_value, std::format("'{}' is not an instrument {}", *text, instrument.venue ? "symbol" : "id")));
            }
            return RowHead{*id, *ts_event, *ts_init};
        }
    };

    // The current row's value in `column` as an F, a Fixed<> such as Price<> or Quantity<>, at
    // `precision`.
    template<typename F>
    std::expected<F, StoreError> fixed_at(const ParquetRows& rows, const std::size_t column, const FixedPrecision precision) {
        const auto text = rows.decimal_text(column);
        if (!text) {
            return std::unexpected(text.error());
        }
        const auto value = F::from(*text, precision);
        if (!value) {
            return std::unexpected(rows.error_at(column, StoreErrc::invalid_value, std::format("{} does not fit at precision {}", *text, precision)));
        }
        return *value;
    }
}
