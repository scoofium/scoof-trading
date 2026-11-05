// PositionHolder on a pair, on a venue the test plays: what fees taken in the base currency,
// and a cash account's having no shorts, make of what it trades.

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/execution/ExecutionClient.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ManualClock.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "robot/Robot.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "scoof/strategy/PositionHolder.h"

namespace {
    using scoof::Money;
    using scoof::Order;
    using scoof::OrderSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using namespace std::chrono_literals;

    // A pair of no real venue: prices at 0.1, sizes in steps of 0.000005 BTC, the least order one.
    const scoof::InstrumentId PAIR = *scoof::InstrumentId::from("BTC-USDT.SIM");
    const scoof::Currency BTC = *scoof::Currency::from(8, "BTC");
    const scoof::Currency USDT = *scoof::Currency::from(8, "USDT");

    scoof::Instruments instruments() {
        scoof::Instruments out;
        const auto spec = *scoof::InstrumentSpec::from(PAIR, Price<>(1, 1), Quantity<>(5, 6), Quantity<>(5, 6));
        out.add(*scoof::CurrencyPair::from(spec, BTC, USDT));
        return out;
    }

    // The venue the test plays: keeps the orders it is sent, and reports what the test says.
    class Venue final: public scoof::ExecutionClient {
    public:
        Venue():
            ExecutionClient("SIM", "SIM") {}

        void start() override {}
        void stop() override {}
        void reset() override {}
        void submit(const Order& order) override { sent.push_back(order); }
        void modify(const Order& /*order*/, const scoof::ModifyOrder& /*command*/) override {}
        void cancel(const Order& /*order*/) override {}

        // Takes the last order sent and fills it whole at 65000.0, charging `fee` hundred-millionths of `currency`.
        void fill_last(const std::int64_t fee, const scoof::Currency& currency) {
            const Order& order = sent.back();
            const std::string id(order.client_order_id().value());
            ASSERT_TRUE(handle_event(scoof::OrderAccepted{.client_order_id = order.client_order_id(), .venue_order_id = *scoof::VenueOrderId::from("v-" + id)}));
            ASSERT_TRUE(handle_event(scoof::OrderFilled{.client_order_id = order.client_order_id(),
                                                        .venue_order_id = *scoof::VenueOrderId::from("v-" + id),
                                                        .instrument_id = PAIR,
                                                        .trade_id = *scoof::TradeId::from("t-" + id),
                                                        .side = order.side(),
                                                        .last_quantity = order.quantity(),
                                                        .last_price = Price<>(650000, 1),
                                                        .commission = Money<>(fee, 8),
                                                        .commission_currency = currency,
                                                        .ts_venue = 1ms,
                                                        .ts_local = 1ms}));
        }

        std::vector<Order> sent;
    };

    // PositionHolder, asked from the test what to hold.
    class Holder final: public scoof::strategies::PositionHolder {
    public:
        // An alias, as MSVC takes a using-declaration of an enum to keep the base's protected
        // access when the enum's values are named through it.
        using Hold = PositionHolder::Hold;

        Holder(const scoof::robot::RobotContext context, RecordingReporter& reporter):
            PositionHolder("holder", context, reporter, PAIR, Quantity<>(1000, 6)) {}

        void on_start() override {
            ASSERT_TRUE(size_up());
        }

        Hold go(const int direction) {
            return hold(direction);
        }
    };

    class PositionHolderTest: public testing::Test {
    protected:
        void SetUp() override {
            auto made = std::make_unique<Venue>();
            venue = made.get();
            ASSERT_NE(node.add_execution_client(std::move(made), [] { return true; }), nullptr);
            holder = &static_cast<Holder&>(node.add_strategy(std::make_unique<Holder>(node.context(), said)));
            ASSERT_TRUE(node.start_data());
            ASSERT_TRUE(node.start_execution());
            ASSERT_TRUE(node.start_strategies());
        }

        [[nodiscard]]
        const scoof::Position* position() {
            return node.execution().position(PAIR);
        }

        scoof::ManualClock clock{100ms};
        RecordingReporter said;
        scoof::robot::Node node{clock, {}, instruments()};
        Venue* venue = nullptr;
        Holder* holder = nullptr;
    };
}

TEST_F(PositionHolderTest, APairIsHeldFlatWhereAShortIsAsked) {
    EXPECT_EQ(holder->go(-1), Holder::Hold::done);
    EXPECT_EQ(holder->go(-1), Holder::Hold::done);
    EXPECT_TRUE(venue->sent.empty());
    EXPECT_EQ(said.lines(ReportLevel::info).size(), 1u) << "said once";
    EXPECT_TRUE(said.said(ReportLevel::info, "BTC-USDT.SIM is a pair, which is not sold short: holding none instead"));

    // From a long, a short is a sell of all of it, which is no reduce-only order: those are for contracts.
    ASSERT_EQ(holder->go(1), Holder::Hold::done);
    venue->fill_last(0, USDT);
    ASSERT_EQ(holder->go(-1), Holder::Hold::done);
    ASSERT_EQ(venue->sent.size(), 2u);
    EXPECT_EQ(venue->sent[1].side(), OrderSide::Sell);
    EXPECT_EQ(venue->sent[1].quantity(), Quantity<>(1000, 6));
    EXPECT_FALSE(venue->sent[1].reduce_only());
}

TEST_F(PositionHolderTest, ALongShortOfTheSizeByItsFeesIsNotBoughtAgain) {
    ASSERT_EQ(holder->go(1), Holder::Hold::done);
    // 0.000002 BTC of the 0.001 bought is the fee: 0.000998, which the step makes 0.000995.
    venue->fill_last(200, BTC);
    EXPECT_EQ(position()->quantity(), Quantity<>(998, 6));
    EXPECT_EQ(holder->go(1), Holder::Hold::done);
    EXPECT_EQ(venue->sent.size(), 1u);

    // Flat, it sells what the step lets it, and a long after starts again from the size.
    ASSERT_EQ(holder->go(0), Holder::Hold::done);
    ASSERT_EQ(venue->sent.size(), 2u);
    EXPECT_EQ(venue->sent[1].quantity(), Quantity<>(995, 6));
    venue->fill_last(0, USDT);
    // 0.000003 is left, less than the step: held, but nothing an order can sell, so none again.
    EXPECT_EQ(position()->quantity(), Quantity<>(3, 6));
    EXPECT_EQ(holder->go(0), Holder::Hold::done);
    EXPECT_EQ(venue->sent.size(), 2u);
    EXPECT_EQ(holder->go(1), Holder::Hold::done);
    ASSERT_EQ(venue->sent.size(), 3u);
    EXPECT_EQ(venue->sent[2].quantity(), Quantity<>(1000, 6));
}

TEST_F(PositionHolderTest, AShortfallBeyondTheFeesIsBought) {
    ASSERT_EQ(holder->go(1), Holder::Hold::done);
    venue->fill_last(0, USDT);
    // Sold elsewhere, a part of it: that is no fee.
    ASSERT_TRUE(node.execution().reset_position({.instrument_id = PAIR, .side = scoof::PositionSide::Long, .quantity = Quantity<>(500, 6),
                                                 .entry_price = Price<>(650000, 1)}));
    EXPECT_EQ(holder->go(1), Holder::Hold::done);
    ASSERT_EQ(venue->sent.size(), 2u);
    EXPECT_EQ(venue->sent[1].quantity(), Quantity<>(500, 6));
}

TEST_F(PositionHolderTest, StoppingClosesWhatAnOrderCanAndSaysWhatIsLeft) {
    ASSERT_EQ(holder->go(1), Holder::Hold::done);
    venue->fill_last(200, BTC);
    holder->stop();
    ASSERT_EQ(venue->sent.size(), 2u);
    EXPECT_EQ(venue->sent[1].side(), OrderSide::Sell);
    EXPECT_EQ(venue->sent[1].quantity(), Quantity<>(995, 6));
    EXPECT_FALSE(venue->sent[1].reduce_only());
    EXPECT_TRUE(said.said(ReportLevel::info, "stopping: 0 orders canceled, closing long 0.000995"));
}
