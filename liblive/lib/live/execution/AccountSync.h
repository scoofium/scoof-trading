#pragma once

#include <cstddef>

namespace scoof::live {
    // What an execution client found of the account when it synced it with the venue's REST API,
    // as it does on each login: what the private stream does not send, or sent while it was
    // down.
    struct AccountSync final {
        std::size_t positions = 0;          // the venue's, passed to the engine
        std::size_t balances = 0;           // the venue's, of the currencies known, passed to the engine
        std::size_t open_orders = 0;        // on the venue
        std::size_t foreign_orders = 0;     // of those, not placed by this client: left from before, or placed elsewhere
        std::size_t foreign_canceled = 0;   // of those, asked to be canceled
        std::size_t looked_up = 0;          // of this client's open orders, closed on the venue meanwhile, asked about
    };
}
