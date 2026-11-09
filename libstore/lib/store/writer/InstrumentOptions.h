#pragma once

#include "model/instrument/Instrument.h"
#include "store/metadata/InstrumentMetadata.h"
#include "store/writer/InstrumentScales.h"
#include "store/writer/ParquetWriterOptions.h"

namespace scoof::store {
    // The options of a ParquetWriter<T> of `instrument`'s data: its decimal columns at the
    // instrument's scales (instrument_scales()), and the instrument itself in the file's
    // metadata (instrument_metadata()), so that the file says what it is of.
    template<typename T>
    [[nodiscard]]
    ParquetWriterOptions instrument_options(const Instrument& instrument) {
        return ParquetWriterOptions{.scales = instrument_scales<T>(spec_of(instrument)), .metadata = instrument_metadata(instrument)};
    }
}
