#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "domain/Identifier.h"
#include "okx/PrivateFeed.h"
#include "okx/PrivateFeedConfig.h"
#include "okx/enums/TradeMode.h"

namespace scoof::adapter::okx {
    // The requests OkxExecutionClient makes of an order.
    enum class OrderRequest: std::uint8_t {
        submit,
        modify,
        cancel,
    };

    // A request about an order that came to nothing the order's events tell: a modify or cancel
    // OKX refused, which leaves the order as it was, or a request whose outcome is unknown.
    struct OrderRequestFailure final {
        ClientOrderId client_order_id;
        OrderRequest request = OrderRequest::submit;
        std::string reason;
        // OKX may have acted on it: its answer was lost, or said it did not know in time. Only
        // what comes on channel "orders", or asking OKX, tells; a submitted order stays
        // submitted until then.
        bool outcome_unknown = false;
    };

    struct ExecutionClientConfig final {
        // The private stream the orders' events come from. Its credentials, demo and clock are
        // the REST requests' as well: a demo key trades on the demo only.
        PrivateFeedConfig feed{};
        // How orders are margined: spot ones, without margin by default, and those of swaps
        // and futures, in cross margin by default. The account's mode must allow it.
        scoof::okx::TradeMode spot_trade_mode = scoof::okx::TradeMode::Cash;
        scoof::okx::TradeMode derivatives_trade_mode = scoof::okx::TradeMode::Cross;
    };

    // What OkxExecutionClient tells besides what it passes the engine, on the loop's thread.
    struct ExecutionClientCallbacks final {
        // As PrivateFeed's. on_order_event and on_position are told after the engine, of the
        // events the REST answers made as well.
        PrivateFeedCallbacks feed{};
        std::function<void(const OrderRequestFailure& failure)> on_request_failed{};
    };

    // What OkxExecutionClient has sent and heard back, for monitoring.
    struct ExecutionClientStats final {
        std::uint64_t submits = 0;   // sent to OKX
        std::uint64_t modifies = 0;  // sent to OKX
        std::uint64_t cancels = 0;   // sent to OKX
        std::uint64_t invalid = 0;   // requests not sent, as OKX could not take them
        std::uint64_t refused = 0;   // by OKX
        std::uint64_t unknown = 0;   // outcomes
        std::uint64_t unhandled = 0; // events and positions the engine did not take, or with no engine
        std::uint64_t forgotten = 0; // closed orders, at the last reset()
    };
}
