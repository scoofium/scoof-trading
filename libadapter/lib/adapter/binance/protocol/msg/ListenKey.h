#pragma once

#include <string>

namespace scoof::binance {
    // POST and PUT /fapi/v1/listenKey: the key of the user data stream, valid for 60 minutes
    // from either. POST hands out the key already active, if there is one.
    struct ListenKey final {
        std::string listen_key;
    };
}
