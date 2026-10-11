#pragma once

#include <vector>

#include "protocol/okx/enums/BookAction.h"
#include "protocol/okx/msg/Book.h"
#include "protocol/okx/msg/ChannelArg.h"

namespace scoof::okx {
    // A push of channel "books" (400 levels), "books-l2-tbt" (400, tick by tick),
    // "books50-l2-tbt" (50), "books5" (5, always a snapshot) or "bbo-tbt" (best bid and ask,
    // always a snapshot).
    struct BookUpdate final {
        ChannelArg arg{};
        BookAction action = BookAction::Snapshot;
        std::vector<Book> data{};
    };
}
