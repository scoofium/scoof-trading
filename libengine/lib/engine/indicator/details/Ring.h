#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <vector>

// One of the windows indicators keep of their last inputs: each updated in constant time,
// allocating only when made.
namespace scoof::indicator::details {
    // The last `capacity` values, oldest first.
    template<typename T>
    class Ring final {
    public:
        explicit Ring(const std::size_t capacity):
            _values(std::max<std::size_t>(capacity, 1)) {}

        // Adds `value`; the oldest, if full, which it replaces.
        [[nodiscard]]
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
}
