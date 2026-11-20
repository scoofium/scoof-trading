#pragma once

#include <string>

namespace scoof::https {
    // The server every request of a client goes to.
    struct HttpsEndpoint final {
        std::string host;
        std::string port = "443"; // HTTPS's; plain HTTP's is 80
    };
}
