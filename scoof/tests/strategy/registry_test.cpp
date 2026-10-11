// Tests for the strategy registry: that a strategy is offered by name with options of its own,
// and that a second one takes no change to the option parser, the plan or the setup.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "model/bar/Bar.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "scoof/backtest_robot/BacktestRunner.h"
#include "scoof/live_robot/RobotOptions.h"
#include "scoof/report/RecordingReporter.h"
#include "scoof/report/ReportLevel.h"
#include "scoof/robot/OptionError.h"
#include "scoof/robot/Robot.h"
#include "scoof/robot/Setup.h"
#include "scoof/robot/StrategyOptions.h"
#include "scoof/robot/TradingPlan.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "scoof/strategy/EmaCross.h"
#include "scoof/strategy/StrategyFactory.h"
#include "scoof/strategy/StrategyRegistry.h"
#include "sim/data/VectorSource.h"

namespace {
    using scoof::Price;
    using scoof::Quantity;
    using scoof::robot::OptionErrc;
    using scoof::robot::OptionError;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::Reporter;
    using scoof::robot::RobotContext;
    using scoof::robot::RobotStrategy;
    using scoof::robot::StrategyFactory;
    using scoof::robot::StrategyRegistry;
    using scoof::robot::StrategyValues;
    using scoof::robot::TradingPlan;
    using namespace std::chrono_literals;

    constexpr std::string_view PERP = "SOLUSDT-PERP.BINANCE";

    // Buys the plan's quantity at the market on the first trade it sees, and holds it: a
    // strategy the robot does not come with, with an option of its own.
    class BuyAndHold final: public RobotStrategy {
    public:
        BuyAndHold(const RobotContext context, const TradingPlan& plan, std::string label, Reporter& reporter):
            RobotStrategy("buyandhold", context),
            _instrument(plan.instrument),
            _qty(plan.qty),
            _label(std::move(label)),
            _reporter(reporter) {}

    protected:
        void on_start() override {
            EXPECT_TRUE(subscribe<scoof::TradeTick>(_instrument.value()));
        }

        void on_trade(const scoof::TradeTick&) override {
            if (!_bought) {
                _bought = true;
                _reporter.info("{}: buying {}", _label, _qty);
                EXPECT_TRUE(market(_instrument, scoof::OrderSide::Buy, _qty));
            }
        }

    private:
        scoof::InstrumentId _instrument;
        Quantity<> _qty;
        std::string _label;
        Reporter& _reporter;
        bool _bought = false;
    };

    StrategyFactory buy_and_hold_factory() {
        return StrategyFactory{
            .name = "buyandhold",
            .about = "buys once and holds",
            .params = {{.name = "label", .fallback = "hold", .help = "what it calls itself"}},
            .check = [](const StrategyValues& values) -> std::expected<void, OptionError> {
                const std::string* label = values.find("label");
                if (label != nullptr && label->empty()) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, "--label needs a name"});
                }
                return {};
            },
            .make = [](const RobotContext context, const TradingPlan& plan, const StrategyValues& values, Reporter& reporter) {
                const std::string* label = values.find("label");
                return std::unique_ptr<RobotStrategy>(std::make_unique<BuyAndHold>(context, plan, label ? *label : "hold", reporter));
            },
        };
    }

    // EmaCross, as the robot comes with it, and BuyAndHold.
    StrategyRegistry two_strategies() {
        StrategyRegistry registry;
        EXPECT_TRUE(registry.add(scoof::robot::ema_cross_factory()));
        EXPECT_TRUE(registry.add(buy_and_hold_factory()));
        return registry;
    }

    template<std::size_t N>
    auto parse(const std::array<std::string_view, N>& args, const StrategyRegistry& registry) {
        return scoof::robot::parse_options(args, registry);
    }
}

TEST(StrategyRegistryTest, OffersItsStrategiesByNameTheFirstByDefault) {
    const StrategyRegistry registry = two_strategies();
    ASSERT_NE(registry.first(), nullptr);
    EXPECT_EQ(registry.first()->name, "emacross");
    ASSERT_NE(registry.find("buyandhold"), nullptr);
    EXPECT_EQ(registry.find("martingale"), nullptr);
    EXPECT_EQ(registry.names(), "emacross, buyandhold");

    EXPECT_TRUE(registry.has_param("fast"));
    EXPECT_TRUE(registry.has_param("label"));
    EXPECT_FALSE(registry.has_param("venue"));

    StrategyRegistry again = two_strategies();
    EXPECT_FALSE(again.add(buy_and_hold_factory())); // one of a name
    EXPECT_EQ(StrategyRegistry().first(), nullptr);
}

TEST(StrategyRegistryTest, ItsUsageListsEachStrategysOptionsAndFallbacks) {
    const std::string usage = two_strategies().usage();
    EXPECT_NE(usage.find("emacross: "), std::string::npos);
    EXPECT_NE(usage.find("--fast VALUE"), std::string::npos);
    EXPECT_NE(usage.find("(default 21)"), std::string::npos);
    EXPECT_NE(usage.find("buyandhold: buys once and holds"), std::string::npos);
    EXPECT_NE(usage.find("--label VALUE"), std::string::npos);
}

TEST(StrategyRegistryTest, TheRobotComesWithEmaCross) {
    const StrategyRegistry& builtin = scoof::robot::builtin_strategies();
    ASSERT_NE(builtin.first(), nullptr);
    EXPECT_EQ(builtin.first()->name, "emacross");
    EXPECT_EQ(builtin.first()->value({}, "fast"), "9");
    EXPECT_EQ(builtin.first()->value({}, "slow"), "21");
    EXPECT_EQ(builtin.first()->value({}, "label"), ""); // no option of its
}

TEST(StrategyRegistryTest, TheParserTakesAStrategysOptionsWithoutKnowingThem) {
    const StrategyRegistry registry = two_strategies();
    const auto options = parse(std::to_array<std::string_view>({"--label", "mine", "--strategy", "buyandhold", "--qty", "0.5"}), registry);
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->strategy.strategy, "buyandhold");
    ASSERT_NE(options->strategy.params.find("label"), nullptr);
    EXPECT_EQ(*options->strategy.params.find("label"), "mine");

    // An option of another strategy than the one asked for is refused, and so is what the
    // strategy itself does not take.
    const auto others = parse(std::to_array<std::string_view>({"--strategy", "buyandhold", "--fast", "5"}), registry);
    ASSERT_FALSE(others);
    EXPECT_EQ(others.error().errc, OptionErrc::conflict);
    EXPECT_EQ(others.error().detail, "--fast is no option of the strategy buyandhold");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--strategy", "buyandhold", "--label", ""}), registry).error().detail, "--label needs a name");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--label", "mine"}), registry).error().detail, "--label is no option of the strategy emacross");

    // Without that strategy, its option is no option at all.
    EXPECT_EQ(scoof::robot::parse_options(std::to_array<std::string_view>({"--label", "mine"})).error().errc, OptionErrc::unknown_option);
}

TEST(StrategyRegistryTest, AStrategyAddedRunsThroughTheSamePlanAndSetup) {
    const StrategyRegistry registry = two_strategies();
    scoof::robot::StrategyOptions options{.qty = "0.5", .strategy = "buyandhold"};
    options.params.set("label", "mine");
    const auto plan = scoof::robot::plan_of(options, PERP, registry);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(plan->strategy, registry.find("buyandhold"));

    auto instruments = scoof::robot::backtest_instruments(*plan, {});
    ASSERT_TRUE(instruments) << instruments.error().detail;
    std::vector<scoof::robot::BacktestData::Data> trades;
    for (int i = 0; i < 3; ++i) {
        const auto at = std::chrono::seconds(i + 1);
        trades.emplace_back(*scoof::TradeTick::from(plan->instrument, Price<>(10000 + i, 2), Quantity<>(1000, 3), scoof::AggressorSide::Buyer, std::to_string(i), at, at));
    }
    std::vector<std::unique_ptr<scoof::robot::BacktestData>> data;
    data.push_back(std::make_unique<scoof::sim::VectorSource<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>>(std::move(trades)));

    RecordingReporter said;
    const auto result = scoof::robot::run_plan(*plan, std::move(*instruments), {}, std::move(data), said);
    ASSERT_TRUE(result) << result.error().detail;
    ASSERT_EQ(result->fills.size(), 1u);
    EXPECT_EQ(result->fills[0].last_quantity, Quantity<>(500, 3));
    EXPECT_EQ(said.lines(ReportLevel::info), std::vector<std::string>{"mine: buying 0.5"});
}
