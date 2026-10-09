#pragma once

#include "common/ExecutionClientCallbacks.h"
#include "okx/PrivateFeedConfig.h"
#include "okx/enums/TradeMode.h"
#include "okx/msg/Account.h"

namespace scoof::adapter::okx {
    struct ExecutionClientConfig final {
        // The private stream the orders' events come from. Its credentials, demo and clock are
        // the REST requests' as well: a demo key trades on the demo only.
        PrivateFeedConfig feed{};
        // How orders are margined: spot ones, without margin by default, and those of swaps
        // and futures, in cross margin by default. The account's mode must allow it.
        scoof::okx::TradeMode spot_trade_mode = scoof::okx::TradeMode::Cash;
        scoof::okx::TradeMode derivatives_trade_mode = scoof::okx::TradeMode::Cross;
    };

    // What OkxExecutionClient tells besides what it passes the engine: balances as OKX's accounts.
    using ExecutionClientCallbacks = adapter::ExecutionClientCallbacks<scoof::okx::Account>;
}
