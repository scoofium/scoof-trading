#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <optional>
#include <vector>

// One of the windows indicators keep of their last inputs: each updated in constant time,
// allocating only when made.
namespace scoof::indicator::details {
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
