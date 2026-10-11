#include <benchmark/benchmark.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "tools/decimal/Fixed.h"

// Fixed arithmetic against the raw std::uint64_t it wraps, which is the floor, and double, which
// is what it replaces. Each benchmark runs over arrays of values rather than constants, so the
// compiler cannot fold the work away, and reports items per second.

namespace {
    using scoof::Fixed;

    constexpr std::size_t COUNT = 4096;
    constexpr std::uint8_t PRICE_PRECISION = 2;
    constexpr std::uint8_t SIZE_PRECISION = 8;

    // Prices around 65000.00 and sizes around 0.01, as for BTCUSDT: products stay in range.
    std::vector<std::uint64_t> random_raws(const std::uint64_t low, const std::uint64_t high, const unsigned seed) {
        std::mt19937_64 rng(seed);
        std::uniform_int_distribution<std::uint64_t> dist(low, high);
        std::vector<std::uint64_t> raws(COUNT);
        for (auto& raw: raws) {
            raw = dist(rng);
        }
        return raws;
    }

    const std::vector<std::uint64_t>& prices() {
        static const auto raws = random_raws(6'000'000, 7'000'000, 1);
        return raws;
    }

    const std::vector<std::uint64_t>& sizes() {
        static const auto raws = random_raws(100'000, 10'000'000, 2);
        return raws;
    }

    template<std::uint8_t P>
    std::vector<Fixed<P>> to_fixed(const std::vector<std::uint64_t>& raws, const std::uint8_t precision) {
        std::vector<Fixed<P>> values;
        values.reserve(raws.size());
        for (const auto raw: raws) {
            values.emplace_back(raw, precision);
        }
        return values;
    }

    std::vector<double> to_double(const std::vector<std::uint64_t>& raws, const double scale) {
        std::vector<double> values;
        values.reserve(raws.size());
        for (const auto raw: raws) {
            values.push_back(static_cast<double>(raw) / scale);
        }
        return values;
    }

    void count_items(benchmark::State& state) {
        state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations() * COUNT));
    }

    // a[i] + b[i], a[i] - b[i]: e.g. a spread from bids and asks.

    void BM_Add_Raw(benchmark::State& state) {
        const auto& a = prices();
        const auto& b = prices();
        std::vector<std::uint64_t> out(COUNT);
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = a[i] + b[COUNT - 1 - i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Add_Raw);

    template<std::uint8_t P>
    void BM_Add_Fixed(benchmark::State& state) {
        const auto a = to_fixed<P>(prices(), PRICE_PRECISION);
        std::vector<Fixed<P>> out(COUNT, Fixed<P>(0, PRICE_PRECISION));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = a[i] + a[COUNT - 1 - i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Add_Fixed<PRICE_PRECISION>)->Name("BM_Add_Fixed<2>");
    BENCHMARK(BM_Add_Fixed<scoof::DYNAMIC_PRECISION>)->Name("BM_Add_Fixed<>");

    template<std::uint8_t P>
    void BM_CheckedAdd_Fixed(benchmark::State& state) {
        const auto a = to_fixed<P>(prices(), PRICE_PRECISION);
        std::vector<Fixed<P>> out(COUNT, Fixed<P>(0, PRICE_PRECISION));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = scoof::checked_add(a[i], a[COUNT - 1 - i]).value_or(Fixed<P>(0, PRICE_PRECISION));
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_CheckedAdd_Fixed<PRICE_PRECISION>)->Name("BM_CheckedAdd_Fixed<2>");
    BENCHMARK(BM_CheckedAdd_Fixed<scoof::DYNAMIC_PRECISION>)->Name("BM_CheckedAdd_Fixed<>");

    void BM_Add_Double(benchmark::State& state) {
        const auto a = to_double(prices(), 1e2);
        std::vector<double> out(COUNT);
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = a[i] + a[COUNT - 1 - i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Add_Double);

    // Running sum: a dependency chain, so latency rather than throughput.

    template<std::uint8_t P>
    void BM_Sum_Fixed(benchmark::State& state) {
        const auto a = to_fixed<P>(sizes(), SIZE_PRECISION);
        for (auto _: state) {
            Fixed<P> total(0, SIZE_PRECISION);
            for (const auto value: a) {
                total += value;
            }
            benchmark::DoNotOptimize(total);
        }
        count_items(state);
    }
    BENCHMARK(BM_Sum_Fixed<SIZE_PRECISION>)->Name("BM_Sum_Fixed<8>");
    BENCHMARK(BM_Sum_Fixed<scoof::DYNAMIC_PRECISION>)->Name("BM_Sum_Fixed<>");

    void BM_Sum_Double(benchmark::State& state) {
        const auto a = to_double(sizes(), 1e8);
        for (auto _: state) {
            double total = 0;
            for (const auto value: a) {
                total += value;
            }
            benchmark::DoNotOptimize(total);
        }
        count_items(state);
    }
    BENCHMARK(BM_Sum_Double);

    // price[i] * size[i]: a notional, exact at the summed precision.

    void BM_Multiply_Raw(benchmark::State& state) {
        const auto& a = prices();
        const auto& b = sizes();
        std::vector<std::uint64_t> out(COUNT);
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = a[i] * b[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Multiply_Raw);

    void BM_Multiply_Fixed(benchmark::State& state) {
        const auto a = to_fixed<PRICE_PRECISION>(prices(), PRICE_PRECISION);
        const auto b = to_fixed<SIZE_PRECISION>(sizes(), SIZE_PRECISION);
        std::vector<Fixed<PRICE_PRECISION + SIZE_PRECISION>> out(COUNT, Fixed<PRICE_PRECISION + SIZE_PRECISION>(0));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = a[i] * b[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Multiply_Fixed)->Name("BM_Multiply_Fixed<2>*Fixed<8>");

    void BM_Multiply_FixedDynamic(benchmark::State& state) {
        const auto a = to_fixed<scoof::DYNAMIC_PRECISION>(prices(), PRICE_PRECISION);
        const auto b = to_fixed<scoof::DYNAMIC_PRECISION>(sizes(), SIZE_PRECISION);
        std::vector<Fixed<>> out(COUNT, Fixed<>(0, 0));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = a[i] * b[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Multiply_FixedDynamic)->Name("BM_Multiply_Fixed<>*Fixed<>");

    void BM_CheckedMultiply_Fixed(benchmark::State& state) {
        const auto a = to_fixed<PRICE_PRECISION>(prices(), PRICE_PRECISION);
        const auto b = to_fixed<SIZE_PRECISION>(sizes(), SIZE_PRECISION);
        using Notional = Fixed<PRICE_PRECISION + SIZE_PRECISION>;
        std::vector<Notional> out(COUNT, Notional(0));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = scoof::checked_mul(a[i], b[i]).value_or(Notional(0));
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_CheckedMultiply_Fixed)->Name("BM_CheckedMultiply_Fixed<2>*Fixed<8>");

    void BM_Multiply_Double(benchmark::State& state) {
        const auto a = to_double(prices(), 1e2);
        const auto b = to_double(sizes(), 1e8);
        std::vector<double> out(COUNT);
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = a[i] * b[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Multiply_Double);

    // The notional back at the price's precision: multiply, then drop 8 digits rounding half up.

    void BM_NotionalAtPricePrecision_Fixed(benchmark::State& state) {
        const auto a = to_fixed<PRICE_PRECISION>(prices(), PRICE_PRECISION);
        const auto b = to_fixed<SIZE_PRECISION>(sizes(), SIZE_PRECISION);
        std::vector<Fixed<PRICE_PRECISION>> out(COUNT, Fixed<PRICE_PRECISION>(0));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = *scoof::rescale<PRICE_PRECISION>(a[i] * b[i]);
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_NotionalAtPricePrecision_Fixed);

    void BM_NotionalAtPricePrecision_FixedDynamic(benchmark::State& state) {
        const auto a = to_fixed<scoof::DYNAMIC_PRECISION>(prices(), PRICE_PRECISION);
        const auto b = to_fixed<scoof::DYNAMIC_PRECISION>(sizes(), SIZE_PRECISION);
        std::vector<Fixed<>> out(COUNT, Fixed<>(0, 0));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = *scoof::rescale(a[i] * b[i], a[i].precision());
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_NotionalAtPricePrecision_FixedDynamic);

    // (a[i] + b[i]) / 2: a mid price, rounded half up.

    void BM_Mid_Fixed(benchmark::State& state) {
        const auto a = to_fixed<PRICE_PRECISION>(prices(), PRICE_PRECISION);
        std::vector<Fixed<PRICE_PRECISION>> out(COUNT, Fixed<PRICE_PRECISION>(0));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = (a[i] + a[COUNT - 1 - i]) / 2;
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Mid_Fixed);

    void BM_Mid_Double(benchmark::State& state) {
        const auto a = to_double(prices(), 1e2);
        std::vector<double> out(COUNT);
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = (a[i] + a[COUNT - 1 - i]) / 2;
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Mid_Double);

    // a[i] < b[i]: e.g. checking a book is not crossed.

    template<std::uint8_t P>
    void BM_Compare_Fixed(benchmark::State& state) {
        const auto a = to_fixed<P>(prices(), PRICE_PRECISION);
        for (auto _: state) {
            std::size_t below = 0;
            for (std::size_t i = 0; i < COUNT; ++i) {
                below += a[i] < a[COUNT - 1 - i] ? 1 : 0;
            }
            benchmark::DoNotOptimize(below);
        }
        count_items(state);
    }
    BENCHMARK(BM_Compare_Fixed<PRICE_PRECISION>)->Name("BM_Compare_Fixed<2>");
    BENCHMARK(BM_Compare_Fixed<scoof::DYNAMIC_PRECISION>)->Name("BM_Compare_Fixed<>");

    void BM_Compare_Double(benchmark::State& state) {
        const auto a = to_double(prices(), 1e2);
        for (auto _: state) {
            std::size_t below = 0;
            for (std::size_t i = 0; i < COUNT; ++i) {
                below += a[i] < a[COUNT - 1 - i] ? 1 : 0;
            }
            benchmark::DoNotOptimize(below);
        }
        count_items(state);
    }
    BENCHMARK(BM_Compare_Double);

    // Parsing, as from an exchange's JSON: prices like "65000.12", sizes like "0.00150000", and
    // long values that take the overflow-checked path.

    std::vector<std::string> decimal_strings(const std::vector<std::uint64_t>& raws, const unsigned precision) {
        std::vector<std::string> strings;
        strings.reserve(raws.size());
        for (const auto raw: raws) {
            auto digits = std::to_string(raw);
            if (digits.size() <= precision) {
                digits.insert(0, precision + 1 - digits.size(), '0');
            }
            digits.insert(digits.size() - precision, ".");
            strings.push_back(std::move(digits));
        }
        return strings;
    }

    void parse_strings(benchmark::State& state, const std::vector<std::string>& strings, const std::uint8_t precision) {
        for (auto _: state) {
            std::uint64_t sum = 0;
            for (const auto& text: strings) {
                sum += Fixed<>::from(text, precision).value_or(Fixed<>(0, precision)).raw();
            }
            benchmark::DoNotOptimize(sum);
        }
        count_items(state);
    }

    void BM_FromString_Price(benchmark::State& state) {
        parse_strings(state, decimal_strings(prices(), PRICE_PRECISION), PRICE_PRECISION); // "65000.12"
    }
    BENCHMARK(BM_FromString_Price);

    void BM_FromString_Size(benchmark::State& state) {
        parse_strings(state, decimal_strings(sizes(), SIZE_PRECISION), SIZE_PRECISION); // "0.00150000"
    }
    BENCHMARK(BM_FromString_Size);

    void BM_FromString_Long(benchmark::State& state) {
        // 18 to 20 digits at precision 8, e.g. "1234567890.12345678": the checked path.
        parse_strings(state, decimal_strings(random_raws(100'000'000'000'000'000, 9'999'999'999'999'999'999u, 3), SIZE_PRECISION), SIZE_PRECISION);
    }
    BENCHMARK(BM_FromString_Long);

    void BM_FromString_Mixed(benchmark::State& state) {
        // Magnitudes spread evenly over 1e-8 to 1e6 at precision 8, as across many symbols:
        // lengths vary from string to string, so the branch predictor cannot learn them.
        std::mt19937_64 rng(4);
        std::uniform_real_distribution<double> exponent(0.0, 14.0);
        std::vector<std::uint64_t> raws(COUNT);
        for (auto& raw: raws) {
            raw = static_cast<std::uint64_t>(std::pow(10.0, exponent(rng)));
        }
        parse_strings(state, decimal_strings(raws, SIZE_PRECISION), SIZE_PRECISION);
    }
    BENCHMARK(BM_FromString_Mixed);

    void BM_FromString_ExtraDigits(benchmark::State& state) {
        // More fraction digits than the precision, rounded away: "0.00150000" at precision 4.
        parse_strings(state, decimal_strings(sizes(), SIZE_PRECISION), 4);
    }
    BENCHMARK(BM_FromString_ExtraDigits);

    void BM_FromDouble(benchmark::State& state) {
        const auto values = to_double(prices(), 1e2);
        for (auto _: state) {
            std::uint64_t sum = 0;
            for (const auto value: values) {
                sum += Fixed<PRICE_PRECISION>::from(value).value_or(Fixed<PRICE_PRECISION>(0, PRICE_PRECISION)).raw();
            }
            benchmark::DoNotOptimize(sum);
        }
        count_items(state);
    }
    BENCHMARK(BM_FromDouble);
}
