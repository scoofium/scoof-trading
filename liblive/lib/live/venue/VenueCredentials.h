#pragma once

#include <string>

namespace scoof::live {
    // An API key, as read from the environment variables a venue names.
    struct VenueCredentials final {
        std::string key{};
        std::string secret{};
        std::string passphrase{}; // for a venue whose keys have one
    };
}
