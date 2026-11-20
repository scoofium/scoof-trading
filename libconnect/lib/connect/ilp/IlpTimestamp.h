#pragma once

#include <chrono>

namespace scoof::ilp {
    // A time ILP writes, in nanoseconds since the epoch, UTC: any coarser std::chrono::sys_time
    // converts to it.
    using IlpTimestamp = std::chrono::sys_time<std::chrono::nanoseconds>;
}
