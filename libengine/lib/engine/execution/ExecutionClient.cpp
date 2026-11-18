#include "engine/execution/ExecutionClient.h"

#include "engine/execution/ExecutionEngine.h"

namespace scoof {
    bool ExecutionClient::handle_event(const OrderEvent& event) {
        return _engine != nullptr && _engine->process(event);
    }

    bool ExecutionClient::handle_snapshot(const PositionSnapshot& snapshot) {
        return _engine != nullptr && _engine->process(snapshot);
    }

    bool ExecutionClient::handle_funding(const FundingPayment& payment) {
        return _engine != nullptr && _engine->process(payment);
    }

    bool ExecutionClient::handle_balances(const std::span<const AccountBalance> balances) {
        return _engine != nullptr && _engine->process(_venue ? _venue->view() : std::string_view{}, balances);
    }
}
