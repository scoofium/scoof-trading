#pragma once

#include <string>

namespace scoof::binance {
    // A push of the user data stream the adapter has no use for, by its event type:
    // TRADE_LITE, which repeats the trades of ORDER_TRADE_UPDATE, ACCOUNT_CONFIG_UPDATE,
    // MARGIN_CALL, and those of algo orders and strategies.
    struct OtherEvent final {
        std::string type;
    };
}
