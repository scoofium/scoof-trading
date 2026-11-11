#pragma once

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/instrument/Instrument.h"
#include "store/metadata/BarTypeMetadata.h"
#include "store/writer/InstrumentOptions.h"
#include "store/writer/ParquetWriterOptions.h"

namespace scoof::store {
    // The options of a ParquetWriter<Bar> of `bar_type`'s bars of `instrument`: those of
    // instrument_options<Bar>(), and the bar type in the file's metadata too
    // (BarTypeMetadata.h), so that the file says what bars it holds.
    [[nodiscard]]
    inline ParquetWriterOptions bar_options(const Instrument& instrument, const BarType& bar_type) {
        ParquetWriterOptions options = instrument_options<Bar>(instrument);
        const FileMetadata bars = bar_type_metadata(bar_type);
        options.metadata.insert(options.metadata.end(), bars.begin(), bars.end());
        return options;
    }
}
