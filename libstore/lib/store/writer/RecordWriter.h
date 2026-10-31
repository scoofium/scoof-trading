#pragma once

#include "model/book/OrderBookDeltas.h"
#include "store/writer/RotatingBookWriter.h"
#include "store/writer/RotatingWriter.h"

namespace scoof::store {
    // What writes a recording of `T`: a RotatingBookWriter of order books, which keeps the book
    // to begin each file with; a RotatingWriter of anything else.
    template<typename T>
    struct RecordWriterOf final {
        using type = RotatingWriter<T>;
    };

    template<>
    struct RecordWriterOf<OrderBookDeltas> final {
        using type = RotatingBookWriter;
    };

    template<typename T>
    using RecordWriter = typename RecordWriterOf<T>::type;
}
