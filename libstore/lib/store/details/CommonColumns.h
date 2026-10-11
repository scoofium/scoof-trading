#pragma once

#include <cstddef>

#include "store/columns/InstrumentSource.h"
#include "store/columns/TimeColumns.h"
#include "store/details/ColumnList.h"

namespace scoof::store::details {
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
}
