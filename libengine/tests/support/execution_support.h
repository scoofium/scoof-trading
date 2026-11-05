#pragma once

// What the execution tests share: an instrument, a client whose venue the test plays, and
// events to report through it.

#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "model/account/AccountBalance.h"
#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instruments.h"
#include "model/order/Order.h"
#include "model/order/OrderParams.h"
#include "model/order/event/OrderEvent.h"

namespace scoof::test {
    using namespace std::chrono_literals;

    inline constexpr std::string_view BTC_PERPETUAL = "BTCUSDT-LINEAR.BYBIT"; // prices at 0.1, sizes at 0.001

    inline const Currency& usdt() {
        static const Currency currency = *Currency::from(8, "USDT");
        return currency;
    }

    inline InstrumentId btc_perpetual() {
        return *InstrumentId::from(BTC_PERPETUAL);
    }

    // Instruments holding BTC_PERPETUAL.
    inline Instruments instruments() {
        Instruments out;
        const auto spec = *InstrumentSpec::from(btc_perpetual(), Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3));
        out.add(Instrument(*CryptoPerpetual::from(spec, *Currency::from(8, "BTC"), usdt(), usdt(), false)));
        return out;
    }

    // A limit buy of `quantity` thousandths at `price` tenths, of BTC_PERPETUAL.
    inline Order limit_buy(const Instruments& registry, const std::string_view id, const std::uint64_t quantity, const std::int64_t price) {
        const InstrumentSpec& spec = spec_of(*registry.find(BTC_PERPETUAL));
        return *Order::from(spec,
                            OrderParams{.client_order_id = *ClientOrderId::from(id), .side = OrderSide::Buy, .type = OrderType::Limit, .quantity = Quantity<>(quantity, 3),
                                        .price = Price<>(price, 1)},
                            0ms);
    }

    // An order of BTC_PERPETUAL: of `quantity` thousandths, a limit at `price` tenths if given,
    // else a market order.
    inline Order order(const Instruments& registry, const std::string_view id, const OrderSide side, const std::uint64_t quantity,
                       const std::optional<std::int64_t> price = std::nullopt) {
        const InstrumentSpec& spec = spec_of(*registry.find(BTC_PERPETUAL));
        return *Order::from(spec,
                            OrderParams{.client_order_id = *ClientOrderId::from(id), .side = side, .type = price ? OrderType::Limit : OrderType::Market,
                                        .quantity = Quantity<>(quantity, 3), .price = price ? std::optional(Price<>(*price, 1)) : std::nullopt,
                                        .time_in_force = price ? TimeInForce::GoodTillCancel : TimeInForce::ImmediateOrCancel},
                            0ms);
    }

    inline OrderEvent accepted(const std::string_view id) {
        return OrderAccepted{.client_order_id = *ClientOrderId::from(id), .venue_order_id = *VenueOrderId::from(std::format("v-{}", id)), .ts_venue = 1ms, .ts_local = 1ms};
    }

    inline OrderEvent canceled(const std::string_view id) {
        return OrderCanceled{.client_order_id = *ClientOrderId::from(id), .ts_venue = 2ms, .ts_local = 2ms};
    }

    // A buy fill of `quantity` thousandths at `price` tenths.
    inline OrderEvent filled(const std::string_view id, const std::string_view trade, const std::uint64_t quantity, const std::int64_t price) {
        return OrderFilled{.client_order_id = *ClientOrderId::from(id),
                           .venue_order_id = *VenueOrderId::from(std::format("v-{}", id)),
                           .instrument_id = btc_perpetual(),
                           .trade_id = *TradeId::from(trade),
                           .side = OrderSide::Buy,
                           .last_quantity = Quantity<>(quantity, 3),
                           .last_price = Price<>(price, 1),
                           .commission = Money<>(0, 8),
                           .commission_currency = usdt(),
                           .ts_venue = 3ms,
                           .ts_local = 3ms};
    }

    // A fill on `side` of `quantity` thousandths at `price` tenths, charged `commission` hundred-millionths of USDT.
    inline OrderEvent fill(const std::string_view id, const std::string_view trade, const OrderSide side, const std::uint64_t quantity, const std::int64_t price,
                           const std::int64_t commission = 0) {
        auto event = std::get<OrderFilled>(filled(id, trade, quantity, price));
        event.side = side;
        event.commission = Money<>(commission, 8);
        return event;
    }

    // "submitted", "accepted", "filled", ...
    inline std::string_view name(const OrderEvent& event) {
        return std::visit([](const auto& concrete) -> std::string_view {
            using T = std::decay_t<decltype(concrete)>;
            if constexpr (std::is_same_v<T, OrderSubmitted>) {
                return "submitted";
            } else if constexpr (std::is_same_v<T, OrderAccepted>) {
                return "accepted";
            } else if constexpr (std::is_same_v<T, OrderRejected>) {
                return "rejected";
            } else if constexpr (std::is_same_v<T, OrderTriggered>) {
                return "triggered";
            } else if constexpr (std::is_same_v<T, OrderUpdated>) {
                return "updated";
            } else if constexpr (std::is_same_v<T, OrderCanceled>) {
                return "canceled";
            } else if constexpr (std::is_same_v<T, OrderExpired>) {
                return "expired";
            } else {
                return "filled";
            }
        }, event);
    }

    // A venue the test plays: what it is asked goes to `log`, as "submit <id>"; the test reports
    // what the venue does through report().
    class ScriptedClient final: public ExecutionClient {
    public:
        ScriptedClient(const std::string_view id, const std::string_view venue, std::vector<std::string>& log):
            ExecutionClient(id, venue),
            _log(log) {}

        void start() override {}
        void stop() override {}
        void reset() override {}

        void submit(const Order& order) override {
            _log.push_back(std::format("submit {}", order.client_order_id().value()));
            if (on_submit) {
                on_submit(order);
            }
        }

        void modify(const Order& order, const ModifyOrder& /*command*/) override {
            _log.push_back(std::format("modify {}", order.client_order_id().value()));
        }

        void cancel(const Order& order) override {
            _log.push_back(std::format("cancel {}", order.client_order_id().value()));
        }

        bool report(const OrderEvent& event) {
            return handle_event(event);
        }

        bool report(const PositionSnapshot& snapshot) {
            return handle_snapshot(snapshot);
        }

        bool report(const FundingPayment& payment) {
            return handle_funding(payment);
        }

        bool report(const std::span<const AccountBalance> balances) {
            return handle_balances(balances);
        }

        // Called with each order submitted, from inside submit(): to answer at once.
        std::function<void(const Order&)> on_submit;

    private:
        std::vector<std::string>& _log;
    };
}
