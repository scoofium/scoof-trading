#pragma once

#include <chrono>
#include <functional>
#include <string_view>

#include "live/execution/AccountSync.h"
#include "live/execution/ExecutionClientCallbacks.h"

namespace scoof::live {
    // What a venue's clients tell, whatever the venue, on the loop's thread. A venue whose
    // clients do not do something never tells it: one that does not sync the account, say.
    struct VenueEvents final {
        std::function<void()> on_logged_in{};
        std::function<void(std::string_view reason)> on_login_failed{};
        std::function<void(std::chrono::milliseconds retry_in)> on_disconnected{};
        std::function<void(const OrderRequestFailure& failure)> on_request_failed{};
        std::function<void(const AccountSync& sync)> on_synced{};
        std::function<void(std::string_view reason)> on_sync_failed{};
    };
}
