#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include "common/DecimalText.h"
#include "okx/enums/BookAction.h"
#include "okx/msg/ChannelArg.h"

namespace scoof::okx {
    struct BookLevel final {
        protocol::Decimal price{0, 0};
        protocol::Decimal size{0, 0}; // zero in an update: the level is gone
        std::uint64_t orders = 0;     // at the level
    };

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

    // A push of channel "books" (400 levels), "books-l2-tbt" (400, tick by tick),
    // "books50-l2-tbt" (50), "books5" (5, always a snapshot) or "bbo-tbt" (best bid and ask,
    // always a snapshot).
    struct BookUpdate final {
        ChannelArg arg{};
        BookAction action = BookAction::Snapshot;
        std::vector<Book> data{};
    };
}
