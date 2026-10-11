#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "connect/https/message/HttpsHeader.h"

namespace scoof::https {
    // A complete response. Error statuses (4xx, 5xx) are responses too, not failures.
    struct HttpsResponse final {
        unsigned status{};
        std::vector<HttpsHeader> headers{};
        std::string body{};

        // The value of the first header named `name`, ignoring case.
        [[nodiscard]]
        std::optional<std::string_view> header(std::string_view name) const;
    };
}
