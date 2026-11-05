#pragma once

#include <chrono>
#include <cstddef>
#include <functional>

namespace scoof::store {
    struct AsyncRecorderOptions final {
        // The items that may wait to be written, of every writer; more are dropped and counted.
        std::size_t capacity = std::size_t{1} << 18;
        // How long the writer's thread waits for items before it looks for files to close.
        std::chrono::milliseconds tick = std::chrono::milliseconds(100);
        // How long after its period a file is closed, given no item of the next, and how long it
        // must have had none at all: long enough for an item received before the period ended,
        // by the clock, to be written first, which would otherwise open a file of the period
        // again. Items of periods long past, as of a replay, keep their file open as they come.
        std::chrono::milliseconds linger = std::chrono::seconds(5);
        // What time it is, as the items' ts_local take it: milliseconds since the epoch. The
        // system clock if empty.
        std::function<std::chrono::milliseconds()> clock{};
    };
}
