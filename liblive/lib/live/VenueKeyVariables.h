#pragma once

#include <string_view>

namespace scoof::live {
    // The environment variables a venue's API key is read from; `passphrase` is empty for a
    // venue whose keys have none.
    struct VenueKeyVariables final {
        std::string_view key;
        std::string_view secret;
        std::string_view passphrase{};
    };
}
