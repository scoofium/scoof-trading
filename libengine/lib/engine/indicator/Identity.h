#pragma once

namespace scoof::indicator {
    // Passes a value on as it is.
    struct Identity final {
        template<typename T>
        constexpr const T& operator()(const T& value) const noexcept {
            return value;
        }
    };
}
