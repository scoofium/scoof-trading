#pragma once

#include "adapter/okx/feed/PrivateFeedConfig.h"
#include "live/execution/ExecutionClientCallbacks.h"
#include "protocol/okx/enums/TradeMode.h"
#include "protocol/okx/msg/Account.h"

namespace scoof::live::okx {
    struct ExecutionClientConfig final {
        // The private stream the orders' events come from. Its credentials, demo and clock are
        // the REST requests' as well: a demo key trades on the demo only.
        adapter::okx::PrivateFeedConfig feed{};
        // How orders are margined: spot ones, without margin by default, and those of swaps
        // and futures, in cross margin by default. The account's mode must allow it.
        scoof::okx::TradeMode spot_trade_mode = scoof::okx::TradeMode::Cash;
        scoof::okx::TradeMode derivatives_trade_mode = scoof::okx::TradeMode::Cross;
    };

    // What OkxExecutionClient tells besides what it passes the engine: balances as OKX's accounts.
    using ExecutionClientCallbacks = live::ExecutionClientCallbacks<scoof::okx::Account>;
}
