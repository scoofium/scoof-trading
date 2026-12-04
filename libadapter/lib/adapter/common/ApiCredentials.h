#pragma once

#include <string>

namespace scoof::adapter {
    // An API key, as a venue issues it, for its private streams and requests. The secret signs
    // the login, or each request, and is never sent; OKX adds a passphrase, chosen when the key
    // was made, which Bybit and Binance have not.
    struct ApiCredentials final {
        std::string key{};
        std::string secret{};
        std::string passphrase{};
    };
}
