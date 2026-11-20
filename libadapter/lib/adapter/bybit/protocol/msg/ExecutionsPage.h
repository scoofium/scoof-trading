#pragma once

#include <string>
#include <vector>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/msg/Execution.h"

namespace scoof::bybit {
    // A page of an account's executions of one category, from GET /v5/execution/list: each as
    // the "execution" topic sends it.
    struct ExecutionsPage final {
        Category category = Category::Linear;
        std::vector<Execution> executions;
        std::string next_page_cursor; // empty on the last page
    };
}
