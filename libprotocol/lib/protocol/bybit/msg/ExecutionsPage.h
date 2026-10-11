#pragma once

#include <string>
#include <vector>

#include "protocol/bybit/enums/Category.h"
#include "protocol/bybit/msg/Execution.h"

namespace scoof::bybit {
    // A page of an account's executions of one category, from GET /v5/execution/list: each as
    // the "execution" topic sends it.
    struct ExecutionsPage final {
        Category category = Category::Linear;
        std::vector<Execution> executions;
        std::string next_page_cursor; // empty on the last page
    };
}
