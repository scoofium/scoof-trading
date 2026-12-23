#pragma once

#include <vector>

namespace scoof::bybit {
    // A push of a private topic, of every category or of one ("order", "order.linear"): the items
    // of `T` it carries.
    template<typename T>
    struct PrivateUpdate final {
        std::vector<T> data;
    };
}
