#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace scoof::ilp {
    // A decimal as ILP writes it, exact: a whole number scaled by a power of ten (123.45 is
    // 12345 at scale 2), kept as the server reads it, in the fewest bytes of two's complement,
    // most significant first.
    class IlpDecimal final {
    public:
        // `unscaled` / 10^`scale`. IlpBuffer refuses a scale above 76.
        [[nodiscard]]
        static constexpr IlpDecimal of(const std::int64_t unscaled, const std::uint8_t scale) noexcept {
            return {static_cast<std::uint64_t>(unscaled), unscaled < 0, scale};
        }

        [[nodiscard]]
        static constexpr IlpDecimal of(const std::uint64_t unscaled, const std::uint8_t scale) noexcept {
            return {unscaled, false, scale};
        }

        [[nodiscard]]
        constexpr std::uint8_t scale() const noexcept {
            return _scale;
        }

        // Two's complement, most significant first, as few as hold the value with its sign.
        [[nodiscard]]
        constexpr std::span<const std::uint8_t> bytes() const noexcept {
            return std::span(_bytes).subspan(_first);
        }

    private:
        // The value's 64 bits, beneath a ninth byte of its sign, so that an unsigned value above
        // INT64_MAX is still positive.
        constexpr IlpDecimal(const std::uint64_t bits, const bool negative, const std::uint8_t scale) noexcept:
            _scale(scale) {
            _bytes[0] = negative ? 0xFF : 0x00;
            for (std::size_t i = 0; i < 8; ++i) {
                _bytes[8 - i] = static_cast<std::uint8_t>(bits >> (8 * i));
            }
            // A leading byte of the sign alone is left out when the next one's top bit says it.
            const std::uint8_t sign = _bytes[0];
            while (_first < _bytes.size() - 1 && _bytes[_first] == sign && (_bytes[_first + 1] & 0x80) == (sign & 0x80)) {
                ++_first;
            }
        }

        std::array<std::uint8_t, 9> _bytes{};
        std::size_t _first{0};
        std::uint8_t _scale;
    };
}
