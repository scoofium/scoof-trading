#pragma once

#include <string_view>

#include "adapter/bybit/protocol/enums/Category.h"

namespace scoof::adapter::bybit {
    // A Bybit symbol and the category it is in.
    struct BybitSymbol final {
        scoof::bybit::Category category = scoof::bybit::Category::Linear;
        std::string_view symbol; // a view into the InstrumentId it was read from
    };
}
