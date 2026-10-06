#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <optional>
#include <vector>

// The windows indicators keep of their last inputs: each updated in constant time, allocating
// only when made.
namespace scoof::indicator::details {
    // The last `capacity` values, oldest first.
    template<typename T>
    class Ring final {
    public:
        explicit Ring(const std::size_t capacity):
            _values(std::max<std::size_t>(capacity, 1)) {}

        // Adds `value`; the oldest, if full, which it replaces.
        std::optional<T> push(const T& value) {
            std::optional<T> evicted;
            if (_size == _values.size()) {
                evicted = _values[_first];
                _values[_first] = value;
                _first = next(_first);
            } else {
                _values[(_first + _size) % _values.size()] = value;
                ++_size;
            }
            return evicted;
        }

        void clear() noexcept {
            _first = 0;
            _size = 0;
        }

        [[nodiscard]]
        bool full() const noexcept {
            return _size == _values.size();
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _size;
        }

        [[nodiscard]]
        std::size_t capacity() const noexcept {
            return _values.size();
        }

    private:
        [[nodiscard]]
        std::size_t next(const std::size_t index) const noexcept {
            return index + 1 == _values.size() ? 0 : index + 1;
        }

        std::vector<T> _values;
        std::size_t _first = 0;
        std::size_t _size = 0;
    };

    // The mean and variance of the last `period` values, by Welford's method, which a value
    // leaving the window updates as stably as one entering it.
    class RollingStats final {
    public:
        explicit RollingStats(const std::size_t period):
            _window(period) {}

        void push(const double value) {
            const double mean = _mean;
            if (const auto old = _window.push(value)) {
                // One in, one out: the count stays.
                _mean += (value - *old) / static_cast<double>(_window.size());
                _m2 += (value - *old) * (value - _mean + *old - mean);
            } else {
                _mean += (value - mean) / static_cast<double>(_window.size());
                _m2 += (value - mean) * (value - _mean);
            }
            // Rounding can leave a constant window's sum of squares just below zero.
            _m2 = std::max(_m2, 0.0);
        }

        void clear() noexcept {
            _window.clear();
            _mean = 0.0;
            _m2 = 0.0;
        }

        // Whether the window holds `period` values.
        [[nodiscard]]
        bool full() const noexcept {
            return _window.full();
        }

        [[nodiscard]]
        double mean() const noexcept {
            return _mean;
        }

        // Of the population, as Bollinger bands take it: the window is all there is.
        [[nodiscard]]
        double variance() const noexcept {
            return _window.size() == 0 ? 0.0 : _m2 / static_cast<double>(_window.size());
        }

    private:
        Ring<double> _window;
        double _mean = 0.0;
        double _m2 = 0.0; // sum of squared deviations from the mean
    };

    // The best of the last `period` values, as `Better` orders them: the greatest for
    // std::greater, the least for std::less. Keeps, in a ring, the values that may yet become
    // the best, best first, each with its position, so that each update is constant amortised.
    template<typename T, typename Better>
    class RollingBest final {
    public:
        explicit RollingBest(const std::size_t period):
            _period(std::max<std::size_t>(period, 1)),
            _candidates(_period) {}

        void push(const T& value) {
            const std::size_t position = _count++;
            // The best leaves once it falls out of the window.
            if (_size != 0 && at(0).position + _period <= position) {
                _front = wrap(_front + 1);
                --_size;
            }
            // Those no better than the newcomer can never be the best again.
            while (_size != 0 && !Better{}(at(_size - 1).value, value)) {
                --_size;
            }
            _candidates[wrap(_front + _size)].emplace(Candidate{.value = value, .position = position});
            ++_size;
        }

        void clear() noexcept {
            _front = 0;
            _size = 0;
            _count = 0;
        }

        [[nodiscard]]
        bool full() const noexcept {
            return _count >= _period;
        }

        // The best in the window; at least one value must have been pushed.
        [[nodiscard]]
        const T& best() const noexcept {
            assert(_size != 0 && "the best of no values");
            return at(0).value;
        }

    private:
        struct Candidate final {
            T value;
            std::size_t position = 0;
        };

        [[nodiscard]]
        std::size_t wrap(const std::size_t index) const noexcept {
            return index % _period;
        }

        [[nodiscard]]
        const Candidate& at(const std::size_t offset) const noexcept {
            return *_candidates[wrap(_front + offset)];
        }

        std::size_t _period;
        std::vector<std::optional<Candidate>> _candidates; // empty until first used: T may have no default
        std::size_t _front = 0;
        std::size_t _size = 0;
        std::size_t _count = 0; // values pushed
    };
}
