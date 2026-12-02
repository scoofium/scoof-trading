#pragma once

#include <optional>
#include <span>
#include <vector>

#include "adapter/binance/protocol/msg/AccountTrade.h"
#include "adapter/binance/protocol/msg/AssetBalance.h"
#include "adapter/binance/protocol/msg/BalanceChange.h"
#include "adapter/binance/protocol/msg/Income.h"
#include "adapter/binance/protocol/msg/Order.h"
#include "adapter/binance/protocol/msg/OrderUpdate.h"
#include "adapter/binance/protocol/msg/PositionChange.h"
#include "adapter/binance/protocol/msg/PositionRisk.h"
#include "adapter/common/execution/ExecutionTrackerBase.h"
#include "model/account/AccountBalance.h"
#include "model/domain/Currencies.h"
#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instruments.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"

namespace scoof::adapter::binance {
    // Keeps the model's orders and positions from Binance's user data stream: ORDER_TRADE_UPDATE,
    // which sends each order whole as it changes, with the fill that changed it if one did, and
    // ACCOUNT_UPDATE, the positions and balances that changed. Each push gives the events it
    // moved its order through, for the owner to pass on. What the REST API says of an order, and
    // of its fills, goes through it too, for one the stream may have missed. Runs on one thread;
    // not thread-safe.
    //
    // As fills come with their order's pushes, in order, nothing waits. Positions are kept in
    // one-way mode.
    class ExecutionTracker final: public ExecutionTrackerBase {
    public:
        // The registries must outlive the tracker.
        ExecutionTracker(const Instruments& instruments, const Currencies& currencies);

        // The events `order` moved its order through, applied, in order, its fill among them;
        // nothing for what is not converted. A rejection, which the stream does not send, comes
        // with the answer to the request: apply() it.
        [[nodiscard]]
        std::vector<OrderEvent> on_order(const scoof::binance::OrderUpdate& order, LocalTime ts_local);

        // The same of `order` as the REST API answers with it, which has no fills: give its
        // fills to on_trade() first, so that its close does not wait for them.
        [[nodiscard]]
        std::vector<OrderEvent> on_order(const scoof::binance::Order& order, LocalTime ts_local);

        // The fill `trade` is of the order `id`, as GET /fapi/v1/userTrades lists it; nothing for
        // one the order has had already.
        [[nodiscard]]
        std::vector<OrderEvent> on_trade(const scoof::binance::AccountTrade& trade, const ClientOrderId& id, LocalTime ts_local);

        // The client id `order` goes by: its own, or Binance's id of it for one placed without.
        [[nodiscard]]
        static std::optional<ClientOrderId> client_order_id(const scoof::binance::Order& order);

        // Binance's view of a position, of an ACCOUNT_UPDATE made at `ts_venue`, or of the REST
        // API; seeds the tracker's when it has none.
        [[nodiscard]]
        std::optional<PositionSnapshot> on_position(const scoof::binance::PositionChange& position, VenueTime ts_venue, LocalTime ts_local);
        [[nodiscard]]
        std::optional<PositionSnapshot> on_position(const scoof::binance::PositionRisk& position, LocalTime ts_local);

        // The balances of the assets the currencies know: their wallet balances. Binance locks
        // nothing of a futures account's balance in its orders, only margin, so none is locked.
        [[nodiscard]]
        std::vector<AccountBalance> on_balances(std::span<const scoof::binance::BalanceChange> balances) const;
        [[nodiscard]]
        std::vector<AccountBalance> on_balances(std::span<const scoof::binance::AssetBalance> balances) const;

        // The funding `income` says a position paid or was paid, applied to the tracker's
        // position; nothing for income not converted, or of a position not kept here. Its
        // amount alone comes on the stream, so it is asked for by REST.
        [[nodiscard]]
        std::optional<FundingPayment> on_funding(const scoof::binance::Income& income, LocalTime ts_local);

    private:
        // The order `id` of `spec`, tracked or adopted of `params`, submitted and accepted as
        // Binance has it; null if it is not tracked and cannot be.
        template<typename Params>
        Tracked* known(const ClientOrderId& id, const VenueOrderId& venue_id, const InstrumentSpec& spec, const Params& params,
                       std::chrono::milliseconds ts, LocalTime ts_local, std::vector<OrderEvent>& applied);

        // Triggers `tracked`'s stop, if it waits for its trigger.
        void triggered(Tracked& tracked, VenueTime ts_venue, LocalTime ts_local, std::vector<OrderEvent>& applied);

        const Currencies& _currencies;
    };
}
