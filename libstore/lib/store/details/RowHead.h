#pragma once

#include <chrono>
#include <expected>
#include <format>

#include "model/domain/InstrumentId.h"
#include "store/StoreError.h"
#include "store/columns/InstrumentSource.h"
#include "store/columns/TimeColumns.h"
#include "store/details/ColumnList.h"
#include "store/details/CommonColumns.h"
#include "store/details/ParquetRows.h"

namespace scoof::store::details {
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
}
