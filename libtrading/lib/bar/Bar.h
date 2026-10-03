#pragma once

#include "Message.h"
#include "domain/Price.h"

namespace scoof {
    class Bar final: public Message {
    public:
        explicit Bar(FixedPrecision precision, SignedValue open, SignedValue close, SignedValue low, SignedValue high, std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
            _precision(precision),
            _open(open),
            _close(close),
            _low(low),
            _high(high) {}
    
        [[nodiscard]]
        Price<> open() const noexcept {
            return Price<>(_open, _precision);
        }

        [[nodiscard]]
        Price<> close() const noexcept {
            return Price<>(_close, _precision);
        }

        [[nodiscard]]
        Price<> low() const noexcept {
            return Price<>(_low, _precision);
        }

        [[nodiscard]]
        Price<> high() const noexcept {
            return Price<>(_high, _precision);
        }

    private:
        FixedPrecision _precision;
        SignedValue _open;
        SignedValue _close;
        SignedValue _low;
        SignedValue _high;
    };
}