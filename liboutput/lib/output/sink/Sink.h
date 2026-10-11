#pragma once

#include <string_view>

namespace scoof::output {
    // Where an AsyncWriter's records go. Called on the writer's thread only, so a sink may block:
    // that is what the writer's thread is for.
    class Sink {
    public:
        virtual ~Sink() = default;

        // Writes `batch`, the records the writer drained in one pass, back to back.
        virtual void write(std::string_view batch) = 0;

        // Hands what was written on, as far as the sink can: to the OS, for a file.
        virtual void flush() {}
    };
}
