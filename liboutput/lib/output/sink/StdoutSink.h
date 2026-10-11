#pragma once

#include <string_view>

#include "output/sink/Sink.h"

namespace scoof::output {
    // Writes to the standard output, handing each batch on at once, so that it shows as soon as
    // the writer drains it.
    class StdoutSink final: public Sink {
    public:
        void write(std::string_view batch) override;
        void flush() override;
    };
}
