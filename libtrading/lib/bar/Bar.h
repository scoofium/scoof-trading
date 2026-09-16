#pragma once

#include "domain/Fixed.h"
#include "domain/FixedRaw.h"
#include <chrono>

namespace scoof {
    class Bar final {
    public:
        explicit Bar(FixedPrecision precision, FixedRaw open, FixedRaw close, FixedRaw low, FixedRaw high, std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept:
            _precision(precision),
            _open(open),
            _close(close),
            _low(low),
            _high(high),
            _ts_event(ts_event),
            _ts_init(ts_init) {}
    
        [[nodiscard]]
        Fixed open() const noexcept {
            return Fixed(_open, _precision);
        }

        [[nodiscard]]
        Fixed close() const noexcept {
            return Fixed(_close, _precision);
        }

        [[nodiscard]]
        Fixed low() const noexcept {
            return Fixed(_low, _precision);
        }

        [[nodiscard]]
        Fixed high() const noexcept {
            return Fixed(_high, _precision);
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_event() const noexcept {
            return _ts_event;
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_init() const noexcept {
            return _ts_init;
        }

    private:
        FixedPrecision _precision;
        FixedRaw _open;
        FixedRaw _close;
        FixedRaw _low;
        FixedRaw _high;
        std::chrono::milliseconds _ts_event;
        std::chrono::milliseconds _ts_init;
    };
}