#pragma once

#include <chrono>
#include <string>
#include <vector>

namespace scoof::bybit {
    // A push of a private topic: its envelope, and the items of `T` it carries.
    template<typename T>
    struct PrivateUpdate final {
        std::string id;
        std::string topic; // e.g. "order", or "order.linear" for one category's
        std::chrono::milliseconds creation_time{};
        std::vector<T> data;
    };
}
