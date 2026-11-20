#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/EventType.h"
#include "adapter/okx/protocol/msg/ChannelArg.h"

namespace scoof::okx {
    // The answer to a request (subscribe, unsubscribe, login, or an error for any of them), or
    // a notice from OKX, e.g. of a restart that will close the connection.
    struct Event final {
        EventType event = EventType::Error;
        std::string id;      // the request's, if it had one
        int code = 0;        // 0 on success
        std::string msg;     // why, when code is not 0
        std::string conn_id;
        std::optional<ChannelArg> arg; // subscribe and unsubscribe: the channel
        std::string channel;           // channel-conn-count: the private channel counted
        std::uint64_t conn_count = 0;  // channel-conn-count: connections subscribed to it

        [[nodiscard]]
        bool ok() const noexcept {
            return code == 0 && event != EventType::Error && event != EventType::ChannelConnCountError;
        }
    };
}
