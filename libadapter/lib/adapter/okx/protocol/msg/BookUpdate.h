#pragma once

#include <vector>

#include "adapter/okx/protocol/enums/BookAction.h"
#include "adapter/okx/protocol/msg/Book.h"
#include "adapter/okx/protocol/msg/ChannelArg.h"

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
