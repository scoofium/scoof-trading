#pragma once

#include <cstddef>
#include <functional>

#include "engine/indicator/Indicator.h"
#include "engine/indicator/details/RollingBest.h"
#include "model/domain/Price.h"

namespace scoof::indicator {
    // The best of the last `period` prices, exact, as `Better` orders them; see Highest and
    // Lowest. Every price must be at one precision, the instrument's.
    template<typename Better>
    class Extreme final {
    public:
        using Input = Price<>;
        using Output = Price<>;

        explicit Extreme(const std::size_t period):
            _window(period) {}

        void update(const Price<> input) {
            _window.push(input);
            _value = _window.best();
        }

        void reset() noexcept {
            _window.clear();
            _value = Price<>(0, 0);
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _window.full();
        }

        [[nodiscard]]
        const Price<>& value() const noexcept {
            return _value;
        }

    private:
        details::RollingBest<Price<>, Better> _window;
        Price<> _value{0, 0}; // a placeholder until the first input
    };

    // The highest of the last `period` prices, e.g. of input::high_price.
    using Highest = Extreme<std::greater<>>;

    // The lowest of the last `period` prices, e.g. of input::low_price.
    using Lowest = Extreme<std::less<>>;

    static_assert(Indicator<Highest>);
    static_assert(Indicator<Lowest>);
}
