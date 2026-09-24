#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace scoof::fix {
    inline constexpr char SOH = '\x01';

    // "10=XXX" plus its SOH; the trailer is always exactly this long.
    inline constexpr std::size_t TRAILER_SIZE = 7;

    // Longest BeginString accepted; real ones are "FIX.4.4" or "FIXT.1.1".
    inline constexpr std::size_t MAX_BEGIN_STRING = 16;

    // Returns the first SOH in [cursor, end), or end. Eight bytes are tested at a time:
    // xor turns every SOH into a zero byte and the classic has-zero-byte trick finds it.
    // Bits above the first zero byte may be false positives, so only the lowest one counts.
    [[nodiscard]]
    inline const char* find_soh(const char* cursor, const char* const end) noexcept {
        if constexpr (std::endian::native == std::endian::little) {
            constexpr std::uint64_t ones = 0x0101010101010101ull;
            constexpr std::uint64_t highs = 0x8080808080808080ull;

            while (end - cursor >= 8) {
                std::uint64_t word;
                std::memcpy(&word, cursor, sizeof(word));
                word ^= ones;

                const std::uint64_t zeros = (word - ones) & ~word & highs;
                if (zeros != 0) {
                    return cursor + (std::countr_zero(zeros) >> 3);
                }

                cursor += 8;
            }
        }

        while (cursor != end && *cursor != SOH) {
            ++cursor;
        }

        return cursor;
    }

    // Sum of all bytes modulo 256. A byte-wide accumulator wraps exactly like the
    // modulo does, which lets the compiler vectorise the loop with plain byte adds.
    [[nodiscard]]
    constexpr std::uint8_t checksum(const char* cursor, const char* const end) noexcept {
        std::uint8_t sum = 0;
        for (; cursor != end; ++cursor) {
            sum = static_cast<std::uint8_t>(sum + static_cast<unsigned char>(*cursor));
        }

        return sum;
    }
}
