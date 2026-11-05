#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include "adapter/common/execution/ExecutionTrackerBase.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "model/account/AccountBalance.h"
#include "model/domain/Currencies.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instruments.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"
#include "protocol/okx/msg/Account.h"
#include "protocol/okx/msg/Bill.h"
#include "protocol/okx/msg/Order.h"
#include "protocol/okx/msg/Position.h"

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
        std::vector<OrderEvent> on_order(const scoof::okx::Order& order, std::chrono::milliseconds ts_local);

        // OKX's view of a position; seeds the tracker's when it has none.
        [[nodiscard]]
        std::optional<PositionSnapshot> on_position(const scoof::okx::Position& position, std::chrono::milliseconds ts_local);

        // The balances of `account`'s currencies, of those the currencies know: its cash
        // balance, and what of it is frozen, in orders and otherwise.
        [[nodiscard]]
        std::vector<AccountBalance> on_account(const scoof::okx::Account& account) const;

        // The funding `bill` says a position paid or was paid, applied to the tracker's
        // position; nothing for a bill not converted, or of a position not kept here. OKX
        // pushes no funding: its bills are asked for by REST.
        [[nodiscard]]
        std::optional<FundingPayment> on_funding(const scoof::okx::Bill& bill, std::chrono::milliseconds ts_local);

    private:
        const Currencies& _currencies;
        const ContractSizes& _sizes;
    };
}
