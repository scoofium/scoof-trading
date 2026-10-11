#pragma once

#include <chrono>
#include <cstddef>

namespace scoof::output {
    struct AsyncWriterOptions final {
        // The bytes each producing thread may have waiting; more is dropped and counted.
        std::size_t ring_capacity = std::size_t{1} << 20;
        // How long the writer's thread sleeps when it finds nothing to write: how late a record
        // may be written, at most, when the writer is idle.
        std::chrono::microseconds idle_sleep = std::chrono::milliseconds(1);
        // How often the sink is flushed while records keep coming; also when the writer goes idle.
        std::chrono::milliseconds flush_interval = std::chrono::milliseconds(100);
    };
}
