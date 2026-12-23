#pragma once

#include <vector>

#include "adapter/okx/protocol/msg/Balance.h"
#include "adapter/okx/protocol/msg/Push.h"

namespace scoof::okx {
    // An account's balances as of a change, from channel "account": each currency's,
    // without the totals in USD, which are not read.
    struct Account final {
        std::vector<Balance> details;
    };

    using AccountUpdate = Push<Account>;
}
