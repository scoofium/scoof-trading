#pragma once

#include "adapter/common/Environment.h"
#include "live/venue/VenueCredentials.h"

namespace scoof::live {
    // Which of a venue's systems is traded on: mainnet, testnet or demo.
    using adapter::Environment;

    // How a venue is traded on.
    struct VenueSettings final {
        Environment environment = Environment::demo;
        VenueCredentials credentials{};
        // Cancel the open orders its client did not place, when it syncs the account.
        bool cancel_foreign_orders = false;
    };
}
