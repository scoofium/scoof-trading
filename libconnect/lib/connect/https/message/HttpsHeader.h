#pragma once

#include <string>

namespace scoof::https {
    struct HttpsHeader final {
        std::string name;
        std::string value;

        friend bool operator==(const HttpsHeader&, const HttpsHeader&) = default;
    };
}
