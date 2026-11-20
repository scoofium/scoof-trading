#pragma once

#include <vector>

#include "adapter/okx/protocol/msg/ChannelArg.h"

namespace scoof::okx {
    // A push of a channel: what it is about, and the items of `T` it carries.
    template<typename T>
    struct Push final {
        ChannelArg arg{};
        std::vector<T> data{};
    };
}
