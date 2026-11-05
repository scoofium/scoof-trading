#pragma once

#include <string>

#include "model/schema/Schema.h"
#include "store/columns/InstrumentSource.h"
#include "store/columns/TimeColumns.h"

// The columns every file of a type with a model Schema has, as ParquetWriter writes them: the
// defaults of the readers of such types, so that a file written here is read back as it is.
namespace scoof::store {
    // The instrument ids of the column of `T`'s "instrument" field.
    template<HasSchema T>
    [[nodiscard]]
    InstrumentSource schema_instrument() {
        InstrumentSource source;
        source.column = std::string(field_name<T>("instrument"));
        return source;
    }

    // `T`'s "ts_venue" and "ts_local" fields, which ParquetWriter writes as TIMESTAMPs.
    template<HasSchema T>
    [[nodiscard]]
    TimeColumns schema_time() {
        TimeColumns time;
        time.ts_venue = std::string(field_name<T>("ts_venue"));
        time.ts_local = std::string(field_name<T>("ts_local"));
        return time;
    }
}
