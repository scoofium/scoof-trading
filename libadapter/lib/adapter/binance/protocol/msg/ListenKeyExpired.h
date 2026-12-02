#pragma once

#include <chrono>
#include <string>

namespace scoof::binance {
    // The user data stream's key has expired: nothing more comes on the stream until it is
    // connected with a new one.
    struct ListenKeyExpired final {
        std::chrono::milliseconds event_time{};
        std::string listen_key;
    };
}
