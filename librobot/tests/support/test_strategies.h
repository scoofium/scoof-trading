#pragma once

// Strategies of the tests' own, for a registry: the robot knows none, so its tests bring theirs.

#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/risk/RiskConfig.h"
#include "model/bar/Bar.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instruments.h"
#include "model/liquidation/Liquidation.h"
#include "model/order/OrderSide.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "output/report/Reporter.h"
#include "robot/Robot.h"
#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyFactory.h"
#include "robot/strategy/StrategyNeeds.h"
#include "robot/strategy/StrategyRegistry.h"
#include "robot/strategy/StrategyValues.h"
#include "tools/str/WholeNumber.h"

namespace scoof::robot::test {
    // The instrument the tests' programs trade by default: prices in cents, sizes in thousandths.
    inline constexpr std::string_view PERP = "SOLUSDT-PERP.BINANCE";

    // Instruments holding PERP alone, settled in USDT.
    inline Instruments perp_alone() {
        const auto usdt = *Currency::from(8, "USDT");
        const auto spec = *InstrumentSpec::from(*InstrumentId::from(PERP), Price(1, 2), Quantity(1, 3), Quantity(1, 3));
        Instruments out;
        out.add(Instrument(*CryptoPerpetual::from(spec, *Currency::from(8, "SOL"), usdt, usdt)));
        return out;
    }

    // `count` trades of `instrument`, a second apart from the first second, at 100.00 and up a cent each.
    inline std::vector<RobotData> trades_of(const InstrumentId& instrument, const int count) {
        std::vector<RobotData> out;
        for (int i = 0; i < count; ++i) {
            const auto at = std::chrono::seconds(i + 1);
            out.emplace_back(*TradeTick::from(instrument, Price(10000 + i, 2), Quantity(1000, 3), AggressorSide::Buyer, std::to_string(i), at, at));
        }
        return out;
    }

    // Buys its size at the market on the first trade of its instrument it sees, and holds it;
    // says each liquidation of its instrument it is given.
    class BuyAndHold final: public RobotStrategy {
    public:
        BuyAndHold(const RobotContext context, const InstrumentId instrument, const Quantity qty, std::string label, output::Reporter& reporter):
            RobotStrategy("buyandhold", context),
            _instrument(instrument),
            _qty(qty),
            _label(std::move(label)),
            _reporter(reporter) {}

    protected:
        void on_start() override {
            if (!subscribe<TradeTick>(_instrument.value()) || !subscribe<Liquidation>(_instrument.value())) {
                _reporter.error("{}: could not subscribe to {}", _label, _instrument.value());
            }
        }

        void on_liquidation(const Liquidation& liquidation) override {
            _reporter.info("{}: a {} of {} liquidated at {}", _label, to_string(liquidation.side()), liquidation.size(), liquidation.price());
        }

        void on_trade(const TradeTick& trade) override {
            _reporter.detail("{}: trade at {}", _label, trade.price());
            if (!_bought) {
                _bought = true;
                _reporter.info("{}: buying {}", _label, _qty);
                if (!market(_instrument, OrderSide::Buy, _qty)) {
                    _reporter.error("{}: the order was not submitted", _label);
                }
            }
        }

    private:
        InstrumentId _instrument;
        Quantity _qty;
        std::string _label;
        output::Reporter& _reporter;
        bool _bought = false;
    };

    // "buyandhold": "instrument", the program's by default; "lots", thousandths bought, 500 by
    // default and at most 5000; "label", what it calls itself; "venue-bars", true if it needs
    // the venue's bars. It asks to be held to its size.
    inline StrategyFactory buy_and_hold_factory() {
        return StrategyFactory{
            .name = "buyandhold",
            .about = "buys once and holds",
            .params = {{.name = "instrument", .fallback = "", .help = "what it buys", .instrument = true},
                       {.name = "lots", .fallback = "500", .help = "thousandths bought"},
                       {.name = "label", .fallback = "hold", .help = "what it calls itself"},
                       {.name = "venue-bars", .fallback = "false", .help = "needs the venue's bars", .flag = true}},
            .needs = [](const StrategyValues& values) -> std::expected<StrategyNeeds, OptionError> {
                const auto instrument = InstrumentId::from(*values.find("instrument"));
                if (!instrument) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} is no instrument id", *values.find("instrument"))});
                }
                const auto lots = whole_number<std::uint64_t>(*values.find("lots"));
                if (!lots || *lots == 0 || *lots > 5000) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"lots\": {} is not 1 to 5000", *values.find("lots"))});
                }
                return StrategyNeeds{.instruments = {*instrument},
                                     .risk = {.limits = {.max_order_quantity = Quantity(*lots, 3), .max_position_quantity = Quantity(*lots, 3)}},
                                     .venue_bars = *values.find("venue-bars") == "true"};
            },
            .make = [](const RobotContext context, const StrategyValues& values, output::Reporter& reporter) -> std::unique_ptr<RobotStrategy> {
                return std::make_unique<BuyAndHold>(context, *InstrumentId::from(*values.find("instrument")),
                                                    Quantity(*whole_number<std::uint64_t>(*values.find("lots")), 3), *values.find("label"), reporter);
            },
        };
    }

    // Does nothing, and trades nothing.
    class Idle final: public RobotStrategy {
    public:
        explicit Idle(const RobotContext context):
            RobotStrategy("idle", context) {}
    };

    // "idle": no instrument, no limits; "pause", a number it does nothing with.
    inline StrategyFactory idle_factory() {
        return StrategyFactory{
            .name = "idle",
            .about = "does nothing",
            .params = {{.name = "pause", .fallback = "0", .help = "seconds it does nothing for"}},
            .needs = [](const StrategyValues&) -> std::expected<StrategyNeeds, OptionError> { return StrategyNeeds{}; },
            .make = [](const RobotContext context, const StrategyValues&, output::Reporter&) -> std::unique_ptr<RobotStrategy> { return std::make_unique<Idle>(context); },
        };
    }

    // BuyAndHold, the default, and Idle.
    inline StrategyRegistry two_strategies() {
        StrategyRegistry registry;
        if (!registry.add(buy_and_hold_factory()) || !registry.add(idle_factory())) {
            std::abort();
        }
        return registry;
    }
}
