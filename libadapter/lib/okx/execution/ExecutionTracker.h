#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include "common/execution/ExecutionTrackerBase.h"
#include "domain/Currencies.h"
#include "instrument/Instruments.h"
#include "okx/instrument/ContractSizes.h"
#include "okx/msg/Order.h"
#include "okx/msg/Position.h"
#include "order/event/OrderEvent.h"
#include "position/PositionSnapshot.h"

namespace scoof::adapter::okx {
    // Keeps the model's orders and positions from OKX's private channels: "orders", which sends
    // each order whole as it changes, with the fill that changed it if one did, and
    // "positions". Each push gives the events it moved its order through, for the owner to pass
    // on. Sizes of linear contracts are in the base currency, see ContractSizes. Runs on one
    // thread; not thread-safe.
    //
    // As fills come with their order's pushes, in order, nothing waits. Positions are kept in
    // net mode.
    class ExecutionTracker final: public ExecutionTrackerBase {
    public:
        // The registries must outlive the tracker.
        ExecutionTracker(const Instruments& instruments, const Currencies& currencies, const ContractSizes& sizes);

        // The events `order` moved its order through, applied, in order, its fill among them;
        // nothing for what is not converted. A rejection, which the "orders" channel does not
        // send, comes with the answer to the request: apply() it.
        [[nodiscard]]
        std::vector<OrderEvent> on_order(const scoof::okx::Order& order, std::chrono::milliseconds ts_init);

        // OKX's view of a position; seeds the tracker's when it has none.
        [[nodiscard]]
        std::optional<PositionSnapshot> on_position(const scoof::okx::Position& position, std::chrono::milliseconds ts_init);

    private:
        const Currencies& _currencies;
        const ContractSizes& _sizes;
    };
}
