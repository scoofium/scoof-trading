#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include "adapter/okx/protocol/msg/BookLevel.h"

namespace scoof::okx {
    struct Book final {
        std::vector<BookLevel> asks; // best first
        std::vector<BookLevel> bids; // best first
        std::chrono::milliseconds ts{};
        // CRC32 of the top 25 levels after this push, as a signed 32-bit integer, to check a
        // book kept from the pushes; absent for "books5" and "bbo-tbt".
        std::optional<std::int32_t> checksum;
        std::optional<std::int64_t> seq_id;
        // The seq_id of the push before; -1 for a snapshot. An update whose prev_seq_id is not
        // the last seq_id means one was missed. Absent for "books5" and "bbo-tbt".
        std::optional<std::int64_t> prev_seq_id;
    };
}
