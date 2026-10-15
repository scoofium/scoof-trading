#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "engine/data/DataEngine.h"
#include "engine/indicator/Bollinger.h"
#include "engine/indicator/Chain.h"
#include "engine/indicator/Cross.h"
#include "engine/indicator/Crossover.h"
#include "engine/indicator/Ema.h"
#include "engine/indicator/Extremes.h"
#include "engine/indicator/IndicatorBinding.h"
#include "engine/indicator/Inputs.h"
#include "engine/indicator/Macd.h"
#include "engine/indicator/Rsi.h"
#include "engine/indicator/Sma.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"

namespace {
    using namespace scoof::indicator;
    using scoof::Bar;
    using scoof::BarType;
    using scoof::Price;
    using scoof::Quantity;
    using namespace std::chrono_literals;

    // Of a made-up series, by tests/indicator/reference.py's plainest reading of each definition.
    constexpr std::array<double, 40> CLOSES{98.40, 104.12, 109.34, 109.66, 112.76, 110.51, 110.97, 110.34, 105.01, 103.43, 98.10, 97.49, 97.97, 95.75, 98.87, 99.21, 104.45, 110.17, 111.88, 117.09, 117.39, 120.46, 122.19, 118.62, 117.98, 112.64, 111.06, 109.74, 105.15, 105.65, 103.45, 106.60, 110.96, 112.21, 117.94, 119.64, 124.84, 129.12, 128.17, 129.87};
    // SMA(5) from index 4
    constexpr std::array<double, 36> SMA5{106.856, 109.27799999999999, 110.648, 110.848, 109.918, 108.05199999999999, 105.57000000000001, 102.874, 100.4, 98.548, 97.636, 97.85799999999999, 99.25, 101.69, 104.91600000000001, 108.55999999999999, 112.196, 115.398, 117.80199999999999, 119.15, 119.328, 118.378, 116.498, 114.008, 111.31400000000001, 108.848, 107.00999999999999, 106.11800000000001, 106.362, 107.774, 110.232, 113.47, 117.11800000000001, 120.75, 123.94200000000001, 126.328};
    // EMA(10) from index 9
    constexpr std::array<double, 31> EMA10{107.454, 105.75327272727272, 104.25085950413222, 103.10888504883546, 101.77090594904719, 101.24346850376588, 100.87374695762664, 101.5239747835127, 103.09597936832857, 104.69307402863247, 106.94706056888111, 108.84577682908454, 110.95745376925099, 112.99973490211444, 114.02160128354818, 114.74131014108488, 114.35925375179671, 113.75938943328822, 113.02859135450855, 111.59612019914336, 110.51500743566275, 109.23046062917862, 108.75219506023706, 109.15361414019395, 109.70932066015868, 111.2058078128571, 112.73929730142854, 114.93942506480516, 117.51771141665877, 119.45449115908444, 121.3482200392509};
    // RSI(14) from index 14
    constexpr std::array<double, 26> RSI14{50.64613692603794, 51.138053060284335, 58.0737894671375, 64.0694271220127, 65.65085873699039, 69.98541735214118, 70.21846476856744, 72.56595420776364, 73.81836208023088, 67.01910659726886, 65.84816012758915, 56.91311535858075, 54.55435913139538, 52.59324793084071, 46.353352023880866, 47.08977773235517, 44.213824663331906, 49.01522802167307, 54.81246287686945, 56.345039579180465, 62.6059235059333, 64.24434549677615, 68.75411995957941, 71.89608938843323, 70.2085128173005, 71.49779129817867};
    // Bollinger(20, 2) from index 19: upper, middle, lower
    constexpr std::array<BandsValue, 21> BANDS20{{{117.69525666052522, 105.276, 92.85674333947478}, {119.28404735412788, 106.22550000000001, 93.16695264587214}, {121.44712686083884, 107.04249999999999, 92.63787313916114}, {123.51774139244368, 107.68499999999999, 91.8522586075563}, {124.65594174776392, 108.133, 91.61005825223607}, {125.36002416596182, 108.394, 91.4279758340382}, {125.54487792939364, 108.50050000000002, 91.4561220706064}, {125.55203082651052, 108.505, 91.45796917348947}, {125.51111634146703, 108.475, 91.43888365853296}, {125.51252976275254, 108.482, 91.45147023724746}, {125.51899078340763, 108.593, 91.66700921659238}, {125.27611509660848, 108.8605, 92.44488490339153}, {124.9303144582143, 109.316, 93.70168554178571}, {124.69348760863139, 109.96549999999999, 95.2375123913686}, {124.00953517127158, 110.7885, 97.56746482872842}, {124.11041881567729, 111.742, 99.37358118432272}, {124.1595261056212, 112.7635, 101.36747389437879}, {125.65975898551451, 113.78299999999999, 101.90624101448546}, {128.21754337503222, 114.7305, 101.2434566249678}, {130.16504309159177, 115.545, 100.92495690840823}, {132.07978862466408, 116.184, 100.28821137533592}}};
    // MACD(5, 10, 4) from index 12
    constexpr std::array<MacdValue, 28> MACD{{{-2.708710380339795, -2.1017120246782888, -0.6069983556615064}, {-2.9207895033834177, -2.4293430161603404, -0.49144648722307727}, {-2.3867242066566945, -2.412295492358882, 0.025571285702187474}, {-1.8992507595538513, -2.20707759923687, 0.3078268396830186}, {-0.7243106514641795, -1.6139708201277938, 0.8896601686636143}, {0.8271300530371093, -0.6375304708618326, 1.4646605238989419}, {1.8823322522779904, 0.3704146183940966, 1.5119176338838938}, {3.1332102850591923, 1.475532885060135, 1.6576773999990573}, {3.671070406875657, 2.353747893786344, 1.3173225130893131}, {4.207111054722475, 3.0950931581607963, 1.1120178965616785}, {4.5066416472012065, 3.6597125537769606, 0.8469290934242459}, {3.8559830826622488, 3.738220765331076, 0.11776231733117282}, {3.170412769722077, 3.5110975670874764, -0.34068479736539947}, {1.7952281887412624, 2.8247498157489908, -1.0295216270077283}, {0.6969318604037653, 1.9736226336109004, -1.276690773207135}, {-0.144377158713894, 1.1264227166809826, -1.2707998753948766}, {-1.2899774019469135, 0.15986266922982406, -1.4498400711767374}, {-1.7609122375317838, -0.6084472934748191, -1.1524649440569648}, {-2.2443971637579807, -1.262827241588084, -0.9815699221698968}, {-1.8948194166232923, -1.5156241116021674, -0.379195305021125}, {-0.9286970444514395, -1.2808532847418763, 0.3521562402904368}, {-0.15604259633033735, -0.8309290093772608, 0.6748864130469234}, {1.1430442296951213, -0.041339713748307916, 1.1843839434434291}, {2.03993739360628, 0.7911711291935273, 1.2487662644127528}, {3.193398065218048, 1.7520619036033356, 1.4413361616147125}, {4.277504003356711, 2.762238743504686, 1.515265259852025}, {4.465652454259214, 3.443604227806497, 1.0220482264527169}, {4.555209036311538, 3.8882461512085134, 0.6669628851030249}}};
    // Highest(7) and Lowest(7) from index 6, in cents
    constexpr std::array<int, 34> HIGHEST7{11276, 11276, 11276, 11276, 11276, 11097, 11097, 11034, 10501, 10343, 10445, 11017, 11188, 11709, 11739, 12046, 12219, 12219, 12219, 12219, 12219, 12219, 12219, 11862, 11798, 11264, 11106, 11221, 11794, 11964, 12484, 12912, 12912, 12987};
    constexpr std::array<int, 34> LOWEST7{9840, 10412, 10501, 10343, 9810, 9749, 9749, 9575, 9575, 9575, 9575, 9575, 9575, 9575, 9887, 9921, 10445, 11017, 11188, 11264, 11106, 10974, 10515, 10515, 10345, 10345, 10345, 10345, 10345, 10345, 10345, 10660, 11096, 11221};

    // Values of the ready ones of `indicator` fed `inputs`, from the first ready.
    template<typename I, typename T>
    std::vector<typename I::Output> run(I& indicator, const std::span<const T> inputs, const std::size_t first_ready) {
        std::vector<typename I::Output> out;
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            indicator.update(inputs[i]);
            EXPECT_EQ(indicator.ready(), i >= first_ready) << "at " << i;
            if (indicator.ready()) {
                out.push_back(indicator.value());
            }
        }
        return out;
    }

    void expect_near(const double actual, const double expected, const std::size_t at) {
        EXPECT_NEAR(actual, expected, 1e-9 * std::max(1.0, std::abs(expected))) << "at " << at;
    }

    template<typename I, std::size_t N>
    void expect_series(I indicator, const std::size_t first_ready, const std::array<double, N>& expected) {
        for (int pass = 0; pass < 2; ++pass) { // and again after reset(), as new
            const auto values = run(indicator, std::span<const double>(CLOSES), first_ready);
            ASSERT_EQ(values.size(), N);
            for (std::size_t i = 0; i < N; ++i) {
                expect_near(values[i], expected[i], i);
            }
            indicator.reset();
            EXPECT_FALSE(indicator.ready());
        }
    }

    // Prices of CLOSES, exact at 2 digits.
    std::vector<Price<>> prices() {
        std::vector<Price<>> out;
        for (const double close: CLOSES) {
            out.emplace_back(static_cast<std::int64_t>(std::llround(close * 100)), 2);
        }
        return out;
    }
}

TEST(Indicators, AveragesMatchTheirDefinitions) {
    expect_series(Sma(5), 4, SMA5);
    expect_series(Ema(10), 9, EMA10);
}

TEST(Indicators, RsiMatchesItsDefinition) {
    expect_series(Rsi(14), 14, RSI14);
}

// StockCharts' worked example of a 14-day RSI, as Wilder computes it: the closes as its
// spreadsheet holds them, to 4 digits, though it shows them to 2.
TEST(Indicators, RsiMatchesAPublishedExample) {
    constexpr std::array<double, 33> closes{44.3389, 44.0902, 44.1497, 43.6124, 44.3278, 44.8264, 45.0955, 45.4245, 45.8433, 46.0826, 45.8931,
                                            46.0328, 45.6140, 46.2820, 46.2820, 46.0028, 46.0328, 46.4116, 46.2222, 45.6439, 46.2122, 46.2521,
                                            45.7137, 46.4515, 45.7835, 45.3548, 44.0288, 44.1783, 44.2181, 44.5672, 43.4205, 42.6628, 43.1314};
    constexpr std::array<double, 19> rsi{70.53, 66.32, 66.55, 69.41, 66.36, 57.97, 62.93, 63.26, 56.06, 62.38, 54.71, 50.42, 39.99, 41.46, 41.87, 45.46, 37.30, 33.08, 37.77};
    Rsi indicator(14);
    const auto values = run(indicator, std::span<const double>(closes), 14);
    ASSERT_EQ(values.size(), rsi.size());
    for (std::size_t i = 0; i < rsi.size(); ++i) {
        EXPECT_NEAR(values[i], rsi[i], 0.005) << "at " << i;
    }
}

TEST(Indicators, RsiOfSeriesThatDoNotFall) {
    Rsi flat(3);
    Rsi rising(3);
    for (int i = 0; i < 6; ++i) {
        flat.update(10.0);
        rising.update(10.0 + i);
    }
    EXPECT_EQ(flat.value(), 50.0); // nothing moved
    EXPECT_EQ(rising.value(), 100.0);
}

TEST(Indicators, BollingerBandsMatchTheirDefinition) {
    Bollinger bands(20, 2.0);
    const auto values = run(bands, std::span<const double>(CLOSES), 19);
    ASSERT_EQ(values.size(), BANDS20.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
        expect_near(values[i].upper, BANDS20[i].upper, i);
        expect_near(values[i].middle, BANDS20[i].middle, i);
        expect_near(values[i].lower, BANDS20[i].lower, i);
    }
}

TEST(Indicators, MacdMatchesItsDefinition) {
    Macd macd(5, 10, 4);
    const auto values = run(macd, std::span<const double>(CLOSES), 10 + 4 - 2);
    ASSERT_EQ(values.size(), MACD.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
        expect_near(values[i].macd, MACD[i].macd, i);
        expect_near(values[i].signal, MACD[i].signal, i);
        expect_near(values[i].histogram, MACD[i].histogram, i);
    }
}

TEST(Indicators, HighestAndLowestAreExactPrices) {
    const auto inputs = prices();
    Highest highest(7);
    Lowest lowest(7);
    const auto highs = run(highest, std::span<const Price<>>(inputs), 6);
    const auto lows = run(lowest, std::span<const Price<>>(inputs), 6);
    ASSERT_EQ(highs.size(), HIGHEST7.size());
    for (std::size_t i = 0; i < highs.size(); ++i) {
        EXPECT_EQ(highs[i], Price<>(HIGHEST7[i], 2)) << "at " << i;
        EXPECT_EQ(lows[i], Price<>(LOWEST7[i], 2)) << "at " << i;
    }
}

TEST(Indicators, AWindowOfOneFollowsItsInput) {
    Highest highest(1);
    Sma sma(1);
    for (const auto price: prices()) {
        highest.update(price);
        sma.update(scoof::indicator::to_double(price));
        EXPECT_EQ(highest.value(), price);
        EXPECT_NEAR(sma.value(), scoof::indicator::to_double(price), 1e-9);
    }
}

TEST(Indicators, VarianceStaysExactFarFromZero) {
    // Large values that differ little: a naive sum of squares loses them.
    Bollinger bands(4, 1.0);
    for (const double offset: {1.0, 2.0, 3.0, 4.0, 1.0, 2.0, 3.0, 4.0}) {
        bands.update(1e9 + offset);
    }
    EXPECT_NEAR(bands.value().middle, 1e9 + 2.5, 1e-6);
    EXPECT_NEAR(bands.value().upper - bands.value().middle, std::sqrt(1.25), 1e-6);
}

TEST(Indicators, CrossoverReportsEachCrossOnce) {
    Crossover cross;
    EXPECT_FALSE(cross.ready());
    const auto step = [&](const double first, const double second) {
        cross.update(Pair{.first = first, .second = second});
        return cross.value();
    };
    EXPECT_EQ(step(1, 2), std::nullopt); // below: no cross yet
    EXPECT_TRUE(cross.ready());
    EXPECT_EQ(step(2, 2), std::nullopt); // touching
    EXPECT_EQ(step(1, 2), std::nullopt); // and back: no cross
    EXPECT_EQ(step(3, 2), Cross::Above);
    EXPECT_EQ(step(4, 2), std::nullopt); // still above
    EXPECT_EQ(step(2, 2), std::nullopt);
    EXPECT_EQ(step(1, 2), Cross::Below); // through the touch
    cross.reset();
    EXPECT_EQ(step(3, 2), std::nullopt); // a new start: no side before
}

// What chains, by the types of values and inputs.
static_assert(Chainable<Ema, Identity, Rsi>);
static_assert(!Chainable<Bollinger, Identity, Rsi>); // BandsValue is not a double
static_assert(!Chainable<Ema, Identity, Highest>);   // a double is not a Price
static_assert(Indicator<Chain<Macd, double (*)(const MacdValue&), Ema>>);

TEST(Indicators, ChainsFeedOneIndicatorFromAnother) {
    // The RSI of an EMA: the RSI starts once the EMA is ready.
    auto rsi_of_ema = chain(Ema(3), Rsi(4));
    Ema ema(3);
    Rsi rsi(4);
    for (const double close: CLOSES) {
        rsi_of_ema.update(close);
        ema.update(close);
        if (ema.ready()) {
            rsi.update(ema.value());
        }
        EXPECT_EQ(rsi_of_ema.ready(), rsi.ready());
        EXPECT_EQ(rsi_of_ema.value(), rsi.value());
    }
    EXPECT_TRUE(rsi_of_ema.ready());

    // A field of a struct value, through a projection.
    auto smoothed = chain(Macd(5, 10, 4), [](const MacdValue& value) { return value.histogram; }, Ema(3));
    for (const double close: CLOSES) {
        smoothed.update(close);
    }
    EXPECT_TRUE(smoothed.ready());
    EXPECT_TRUE(smoothed.first().ready());
}

// Bindings, in a DataEngine of bars.
namespace {
    using Engine = scoof::DataEngine<Bar>;

    const BarType& bar_type() {
        static const BarType type = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
        return type;
    }

    Bar bar(const std::size_t i) {
        const Price<> close(static_cast<std::int64_t>(std::llround(CLOSES[i] * 100)), 2);
        return *Bar::from(bar_type(), close, close, close, close, Quantity<>(1, 0), std::chrono::minutes(i + 1), std::chrono::minutes(i + 1));
    }
}

TEST(IndicatorBindings, UpdateBeforeTheStrategySeesTheBar) {
    Engine::Bus bus;
    Engine engine(bus);
    const std::string topic = Engine::topic<Bar>(bar_type().to_string());
    // A strategy's handler, at the default priority, though subscribed before the binding.
    std::vector<double> seen;
    std::function<void()> look;
    auto strategy = bus.subscribe<Bar>(topic, [&](const Bar&) { look(); });
    auto sma = bind_indicator<Bar>(bus, topic, Sma(5), input::close);
    look = [&] {
        if (sma.ready()) {
            seen.push_back(sma.value());
        }
    };
    for (std::size_t i = 0; i < CLOSES.size(); ++i) {
        ASSERT_TRUE(engine.process(bar(i)));
    }
    ASSERT_EQ(seen.size(), SMA5.size());
    for (std::size_t i = 0; i < seen.size(); ++i) {
        expect_near(seen[i], SMA5[i], i);
    }
}

TEST(IndicatorBindings, WarmUpWithHistoryThenGoOnLive) {
    Engine::Bus bus;
    Engine engine(bus);
    const std::string topic = Engine::topic<Bar>(bar_type().to_string());
    auto highest = bind_indicator<Bar>(bus, topic, Highest(7), input::high_price);

    std::vector<Bar> history;
    for (std::size_t i = 0; i < 10; ++i) {
        history.push_back(bar(i));
    }
    highest.warm_up(history);
    EXPECT_TRUE(highest.ready());
    EXPECT_EQ(highest.value(), Price<>(HIGHEST7[10 - 7], 2));

    for (std::size_t i = 10; i < CLOSES.size(); ++i) {
        ASSERT_TRUE(engine.process(bar(i)));
        EXPECT_EQ(highest.value(), Price<>(HIGHEST7[i - 6], 2)) << "at " << i;
    }
}

TEST(IndicatorBindings, EndWithTheirBinding) {
    Engine::Bus bus;
    Engine engine(bus);
    const std::string topic = Engine::topic<Bar>(bar_type().to_string());
    {
        auto ema = bind_indicator<Bar>(bus, topic, Ema(3), input::close);
        ASSERT_TRUE(engine.process(bar(0)));
    }
    ASSERT_TRUE(engine.process(bar(1))); // nothing left to update: no crash
}

TEST(CrossNames, NameEachValue) {
    EXPECT_EQ(to_string(scoof::indicator::Cross::Above), "above");
    EXPECT_EQ(std::format("{}", scoof::indicator::Cross::Below), "below");
}
