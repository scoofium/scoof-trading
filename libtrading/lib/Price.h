#pragma once

#include <cstdint>
#include <limits>

namespace scoof {
    static constexpr std::uint8_t DYNAMIC_PRECISION = std::numeric_limits<std::uint8_t>::max();

    template<std::uint8_t P>
    class PriceBase {
    public:
        explicit PriceBase(std::uint64_t raw, std::uint8_t) noexcept:
            _raw(raw) {}

    protected:
        std::uint64_t _raw;
        static constexpr std::uint8_t _precision = P;
    };

    template<>
    class PriceBase<DYNAMIC_PRECISION> {
    public:
        explicit PriceBase(std::uint64_t raw, std::uint8_t precision) noexcept:
            _raw(raw),
            _precision(precision) {}

    protected:
        std::uint64_t _raw;
        std::uint8_t _precision;
    };

    template<std::uint8_t P = DYNAMIC_PRECISION>
    class Price final: public PriceBase<P> {
    public:
        using PriceBase<P>::PriceBase;
    };
}
