#pragma once

#include <string>

namespace scoof::ws {
    struct WSEndpoint final {
        std::string host;
        std::string port = "443";
        std::string target = "/";
    };
}
