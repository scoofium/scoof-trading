#pragma once

#include <chrono>
#include <expected>
#include <format>

#include "model/domain/InstrumentId.h"
#include "model/domain/Timestamp.h"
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
        VenueTime ts_venue;
        LocalTime ts_local;

        [[nodiscard]]
        static std::expected<RowHead, StoreError> read(const ParquetRows& rows, const CommonColumns& columns, const InstrumentSource& instrument, const TimeColumns& time,
                                                       const std::chrono::milliseconds last_event) {
            const auto ts_venue = rows.time(columns.ts_venue, time.ts_venue_unit);
            if (!ts_venue) {
                return std::unexpected(ts_venue.error());
            }
            if (*ts_venue < last_event) {
                return std::unexpected(rows.error_at(columns.ts_venue, StoreErrc::time_went_backwards, std::format("{} after {}", *ts_venue, last_event)));
            }
            auto ts_local = columns.ts_local == ColumnList::NONE ? ts_venue : rows.time(columns.ts_local, time.ts_local_unit);
            if (!ts_local) {
                return std::unexpected(ts_local.error());
            }
            if (instrument.id) {
                return RowHead{*instrument.id, *ts_venue, *ts_local};
            }
            const auto text = rows.text(columns.instrument);
            if (!text) {
                return std::unexpected(text.error());
            }
            const auto id = instrument.venue ? InstrumentId::from(*text, *instrument.venue) : InstrumentId::from(*text);
            if (!id) {
                return std::unexpected(rows.error_at(columns.instrument, StoreErrc::invalid_value, std::format("'{}' is not an instrument {}", *text, instrument.venue ? "symbol" : "id")));
            }
            return RowHead{*id, *ts_venue, *ts_local};
        }
    };
}
