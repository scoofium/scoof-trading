#pragma once

#include <bit>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>

#include "domain/MathUtils.h"

namespace scoof::fix {
    inline constexpr char SOH = '\x01';

    // "10=XXX" plus its SOH; the trailer is always exactly this long.
    inline constexpr std::size_t TRAILER_SIZE = 7;
}

namespace scoof::fix::detail {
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

    [[nodiscard]]
    constexpr std::uint32_t count_digits(const std::uint64_t value) noexcept {
        std::uint32_t digits = 1;
        while (digits < std::size(scoof::detail::POW10_U64) && value >= scoof::detail::POW10_U64[digits]) {
            ++digits;
        }

        return digits;
    }

    inline constexpr char DIGIT_PAIRS[] =
        "00010203040506070809"
        "10111213141516171819"
        "20212223242526272829"
        "30313233343536373839"
        "40414243444546474849"
        "50515253545556575859"
        "60616263646566676869"
        "70717273747576777879"
        "80818283848586878889"
        "90919293949596979899";

    // Writes exactly `digits` characters, the low digits of `value`, zero padded on the left.
    constexpr void write_digits_backwards(char* const end, std::uint64_t value, const std::uint32_t digits) noexcept {
        char* cursor = end;
        char* const begin = end - digits;
        while (cursor - begin >= 2) {
            const std::size_t pair = static_cast<std::size_t>(value % 100) * 2;
            value /= 100;
            *--cursor = DIGIT_PAIRS[pair + 1];
            *--cursor = DIGIT_PAIRS[pair];
        }

        if (cursor != begin) {
            *--cursor = static_cast<char>('0' + value % 10);
        }
    }

    constexpr char* write_uint(char* const out, const std::uint64_t value) noexcept {
        const std::uint32_t digits = count_digits(value);
        write_digits_backwards(out + digits, value, digits);
        return out + digits;
    }

    // Accepts one or more digits and nothing else, rejecting values that overflow T.
    template<std::integral T>
    [[nodiscard]]
    constexpr std::optional<T> parse_int(const std::string_view text) noexcept {
        const char* cursor = text.data();
        const char* const end = cursor + text.size();

        bool negative = false;
        if constexpr (std::is_signed_v<T>) {
            if (cursor != end && *cursor == '-') {
                negative = true;
                ++cursor;
            }
        }

        if (cursor == end) {
            return std::nullopt;
        }

        std::uint64_t magnitude = 0;
        if (static_cast<std::size_t>(end - cursor) <= scoof::detail::SAFE_DIGITS) {
            scoof::detail::fold_digits<false>(magnitude, cursor, end);
        } else if (!scoof::detail::fold_digits<true>(magnitude, cursor, end)) {
            return std::nullopt;
        }

        if (cursor != end) {
            return std::nullopt;
        }

        using U = std::make_unsigned_t<T>;
        constexpr std::uint64_t max = std::numeric_limits<T>::max();
        if constexpr (std::is_signed_v<T>) {
            if (negative) {
                if (magnitude > max + 1) {
                    return std::nullopt;
                }

                // Two's complement negation in the unsigned domain covers the minimum too.
                return static_cast<T>(static_cast<U>(0u - static_cast<U>(magnitude)));
            }
        }

        if (magnitude > max) {
            return std::nullopt;
        }

        return static_cast<T>(magnitude);
    }

    [[nodiscard]]
    constexpr bool read_fixed_digits(const char* const cursor, const std::uint32_t digits, std::uint32_t& out) noexcept {
        std::uint32_t value = 0;
        for (std::uint32_t i = 0; i < digits; ++i) {
            if (!scoof::detail::is_digit(cursor[i])) {
                return false;
            }

            value = value * 10 + static_cast<std::uint32_t>(scoof::detail::digit_of(cursor[i]));
        }

        out = value;
        return true;
    }

    // UTCTimestamp: YYYYMMDD-HH:MM:SS with an optional fraction of one to nine digits.
    [[nodiscard]]
    constexpr std::optional<std::chrono::sys_time<std::chrono::nanoseconds>> parse_timestamp(const std::string_view text) noexcept {
        constexpr std::size_t base_size = 17;
        if (text.size() < base_size) {
            return std::nullopt;
        }

        const char* const s = text.data();
        std::uint32_t year = 0;
        std::uint32_t month = 0;
        std::uint32_t day = 0;
        std::uint32_t hour = 0;
        std::uint32_t minute = 0;
        std::uint32_t second = 0;

        if (!read_fixed_digits(s, 4, year) || !read_fixed_digits(s + 4, 2, month) || !read_fixed_digits(s + 6, 2, day)
            || s[8] != '-' || !read_fixed_digits(s + 9, 2, hour) || s[11] != ':' || !read_fixed_digits(s + 12, 2, minute)
            || s[14] != ':' || !read_fixed_digits(s + 15, 2, second)) {
            return std::nullopt;
        }

        // A leap second is spelled 60 on the wire; it folds into the next minute.
        if (hour > 23 || minute > 59 || second > 60) {
            return std::nullopt;
        }

        const std::chrono::year_month_day date{
            std::chrono::year(static_cast<int>(year)),
            std::chrono::month(month),
            std::chrono::day(day)
        };

        if (!date.ok()) {
            return std::nullopt;
        }

        std::uint64_t nanos = 0;
        if (text.size() > base_size) {
            const std::size_t fraction = text.size() - base_size - 1;
            if (s[base_size] != '.' || fraction == 0 || fraction > 9) {
                return std::nullopt;
            }

            for (std::size_t i = base_size + 1; i < text.size(); ++i) {
                if (!scoof::detail::is_digit(s[i])) {
                    return std::nullopt;
                }

                nanos = nanos * 10 + scoof::detail::digit_of(s[i]);
            }

            nanos *= scoof::detail::POW10_U64[9 - fraction];
        }

        // Summed in 64-bit seconds: hours and minutes may have a 32-bit rep. Nanoseconds
        // since the epoch only reach the years 1677-2262, beyond which there is no answer.
        using namespace std::chrono;
        using Nanos = nanoseconds::rep;
        constexpr Nanos per_second = 1'000'000'000;
        const auto whole_seconds = static_cast<Nanos>(sys_seconds(sys_days(date)).time_since_epoch().count())
            + static_cast<Nanos>(hour) * 3600
            + static_cast<Nanos>(minute) * 60
            + static_cast<Nanos>(second);

        constexpr Nanos lowest = std::numeric_limits<Nanos>::min() / per_second + 1;
        constexpr Nanos highest = std::numeric_limits<Nanos>::max() / per_second - 1;
        if (whole_seconds < lowest || whole_seconds > highest) {
            return std::nullopt;
        }

        return sys_time<nanoseconds>(nanoseconds(whole_seconds * per_second + static_cast<Nanos>(nanos)));
    }

    // Fraction digits a timestamp of duration D is written with: 0, 3, 6 or 9.
    template<typename D>
    inline constexpr std::uint32_t TIMESTAMP_FRACTION =
        std::ratio_greater_equal_v<typename D::period, std::ratio<1>> ? 0
        : std::ratio_greater_equal_v<typename D::period, std::milli> ? 3
        : std::ratio_greater_equal_v<typename D::period, std::micro> ? 6
        : 9;

    template<typename D>
    inline constexpr std::size_t TIMESTAMP_SIZE = 17 + (TIMESTAMP_FRACTION<D> == 0 ? 0 : 1 + TIMESTAMP_FRACTION<D>);

    // Returns the end of the written text, or nullptr for a year outside 0000-9999.
    template<typename D>
    constexpr char* write_timestamp(char* const out, const std::chrono::sys_time<D> time) noexcept {
        using namespace std::chrono;
        constexpr std::uint32_t fraction = TIMESTAMP_FRACTION<D>;
        using Unit = std::conditional_t<fraction == 0, seconds,
                     std::conditional_t<fraction == 3, milliseconds,
                     std::conditional_t<fraction == 6, microseconds, nanoseconds>>>;

        const sys_time<Unit> truncated = floor<Unit>(time);
        const sys_days days = floor<std::chrono::days>(truncated);
        const year_month_day date(days);
        const int year = static_cast<int>(date.year());
        if (year < 0 || year > 9999) {
            return nullptr;
        }

        const auto since_midnight = static_cast<std::uint64_t>((truncated - days).count());
        const std::uint64_t per_second = scoof::detail::POW10_U64[fraction];
        const std::uint64_t second_of_day = since_midnight / per_second;

        write_digits_backwards(out + 4, static_cast<std::uint64_t>(year), 4);
        write_digits_backwards(out + 6, static_cast<unsigned>(date.month()), 2);
        write_digits_backwards(out + 8, static_cast<unsigned>(date.day()), 2);
        out[8] = '-';
        write_digits_backwards(out + 11, second_of_day / 3600, 2);
        out[11] = ':';
        write_digits_backwards(out + 14, second_of_day / 60 % 60, 2);
        out[14] = ':';
        write_digits_backwards(out + 17, second_of_day % 60, 2);

        if constexpr (fraction != 0) {
            out[17] = '.';
            write_digits_backwards(out + 18 + fraction, since_midnight % per_second, fraction);
        }

        return out + TIMESTAMP_SIZE<D>;
    }

    // Length fields announce how many bytes the data field right after them holds, and
    // that data may itself contain SOH. Returns the data tag, or zero for other tags.
    [[nodiscard]]
    constexpr std::uint32_t data_tag_for(const std::uint32_t length_tag) noexcept {
        switch (length_tag) {
            case 90:   // SecureDataLen -> SecureData
            case 95:   // RawDataLength -> RawData
            case 212:  // XmlDataLen -> XmlData
            case 348:  // EncodedIssuerLen
            case 350:  // EncodedSecurityDescLen
            case 352:  // EncodedListExecInstLen
            case 354:  // EncodedTextLen
            case 356:  // EncodedSubjectLen
            case 358:  // EncodedHeadlineLen
            case 360:  // EncodedAllocTextLen
            case 362:  // EncodedUnderlyingIssuerLen
            case 364:  // EncodedUnderlyingSecurityDescLen
            case 445:  // EncodedListStatusTextLen
            case 618:  // EncodedLegIssuerLen
            case 621:  // EncodedLegSecurityDescLen
                return length_tag + 1;
            case 93:   // SignatureLength -> Signature
                return 89;
            default:
                return 0;
        }
    }
}
