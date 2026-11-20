#pragma once

#include <string>
#include <vector>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/msg/Position.h"

namespace scoof::bybit {
    // A page of an account's positions of one category, from GET /v5/position/list: each as the
    // "position" topic sends it.
    struct PositionsPage final {
        Category category = Category::Linear;
        std::vector<Position> positions;
        std::string next_page_cursor; // empty on the last page
    };
}
