#pragma once

#include <cstddef>

#include "store/columns/InstrumentSource.h"
#include "store/columns/TimeColumns.h"
#include "store/details/ColumnList.h"

namespace scoof::store::details {
    // The columns of the instrument and the times, which every kind of row has.
    struct CommonColumns final {
        std::size_t ts_venue = ColumnList::NONE;
        std::size_t ts_local = ColumnList::NONE;
        std::size_t instrument = ColumnList::NONE;

        static CommonColumns add_to(ColumnList& list, const InstrumentSource& instrument, const TimeColumns& time) {
            CommonColumns common;
            common.ts_venue = list.add(time.ts_venue, ColumnKind::time);
            common.ts_local = list.add(time.ts_local, ColumnKind::time);
            if (!instrument.id) {
                common.instrument = list.add(instrument.column, ColumnKind::text);
            }
            return common;
        }
    };
}
