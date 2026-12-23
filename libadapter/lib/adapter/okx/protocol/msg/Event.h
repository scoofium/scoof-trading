#pragma once

#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/EventType.h"
#include "adapter/okx/protocol/msg/ChannelArg.h"

namespace scoof::okx {
    // The answer to a request (subscribe, unsubscribe, login, or an error for any of them), or
    // a notice from OKX, e.g. of a restart that will close the connection.
    struct Event final {
        EventType event = EventType::Error;
        std::string id;  // the request's, if it had one
        int code = 0;    // 0 on success
        std::string msg; // why, when code is not 0
        std::optional<ChannelArg> arg; // subscribe and unsubscribe: the channel

        [[nodiscard]]
        bool ok() const noexcept {
            return code == 0 && event != EventType::Error && event != EventType::ChannelConnCountError;
        }
    };
}
