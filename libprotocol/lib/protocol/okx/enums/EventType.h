#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // What an event message answers or announces.
    enum class EventType: std::uint8_t {
        Subscribe,
        Unsubscribe,
        Login,
        Error,
        Notice,
        ChannelConnCount,
        ChannelConnCountError
    };

    constexpr auto enum_names(EventType) noexcept {
        return std::to_array<std::string_view>({"subscribe", "unsubscribe", "login", "error", "notice", "channel-conn-count", "channel-conn-count-error"});
    }
}
