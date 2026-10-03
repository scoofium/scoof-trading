#pragma once

#include "decimal/Fixed.h"
#include "decimal/FixedRaw.h"
#include "Message.h"

namespace scoof {
    class Bar final: public Message {
    public:
        explicit Bar(FixedPrecision precision, FixedRaw open, FixedRaw close, FixedRaw low, FixedRaw high, std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
            _precision(precision),
            _open(open),
            _close(close),
            _low(low),
            _high(high) {}
    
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

    private:
        FixedPrecision _precision;
        FixedRaw _open;
        FixedRaw _close;
        FixedRaw _low;
        FixedRaw _high;
    };
}