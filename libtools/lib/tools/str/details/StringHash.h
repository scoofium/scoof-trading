#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string_view>
#include <type_traits>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

namespace scoof::details {
    // The constants of wyhash (Wang Yi, public domain): odd, with balanced bits.
    inline constexpr std::uint64_t HASH_SECRET[4] = {
        0xa0761d6478bd642full, 0xe7037ed1a0b428dbull, 0x8ebc6af09c88c6e3ull, 0x589965cc75374cc3ull,
    };

    // The full 128-bit product of a and b, in 64-bit halves, without a 128-bit type. Always
    // compiled, so that tests check it where the fast paths below are used instead.
    constexpr void multiply_portable(std::uint64_t& a, std::uint64_t& b) noexcept {
        const std::uint64_t ha = a >> 32;
        const std::uint64_t hb = b >> 32;
        const std::uint64_t la = static_cast<std::uint32_t>(a);
        const std::uint64_t lb = static_cast<std::uint32_t>(b);
        const std::uint64_t high = ha * hb;
        const std::uint64_t middle0 = ha * lb;
        const std::uint64_t middle1 = hb * la;
        const std::uint64_t low = la * lb;
        const std::uint64_t t = low + (middle0 << 32);
        std::uint64_t carry = t < low;
        const std::uint64_t lo = t + (middle1 << 32);
        carry += lo < t;
        b = high + (middle0 >> 32) + (middle1 >> 32) + carry;
        a = lo;
    }

    // The full 128-bit product, low half in a and high half in b.
    constexpr void multiply(std::uint64_t& a, std::uint64_t& b) noexcept {
#if defined(__SIZEOF_INT128__)
        __extension__ using Wide = unsigned __int128; // a GCC/Clang extension; __extension__ keeps -Wpedantic quiet
        const auto product = static_cast<Wide>(a) * b;
        a = static_cast<std::uint64_t>(product);
        b = static_cast<std::uint64_t>(product >> 64);
#elif defined(_MSC_VER) && defined(_M_X64)
        a = _umul128(a, b, &b);
#else
        multiply_portable(a, b);
#endif
    }

    constexpr std::uint64_t mix(std::uint64_t a, std::uint64_t b) noexcept {
        multiply(a, b);
        return a ^ b;
    }

    // Unaligned little-endian reads; memcpy compiles to a single load.
    constexpr std::uint64_t read8(const char* p) noexcept {
        std::uint64_t value;
        std::memcpy(&value, p, 8);
        if constexpr (std::endian::native == std::endian::big) {
            value = std::byteswap(value);
        }
        return value;
    }

    constexpr std::uint64_t read4(const char* p) noexcept {
        std::uint32_t value;
        std::memcpy(&value, p, 4);
        if constexpr (std::endian::native == std::endian::big) {
            value = std::byteswap(value);
        }
        return value;
    }

    // 1 to 3 bytes, all of them.
    constexpr std::uint64_t read3(const char* p, const std::size_t size) noexcept {
        const auto byte = [p](const std::size_t i) { return static_cast<std::uint64_t>(static_cast<unsigned char>(p[i])); };
        return byte(0) << 16 | byte(size >> 1) << 8 | byte(size - 1);
    }

    // A fast, well-mixed 64-bit hash of the bytes of `text`, after wyhash: about twice as fast as
    // std::hash<std::string_view> on short strings and three times on long ones, and inline. Not
    // cryptographic, so not for keys an attacker chooses to collide. It is the hash of every CString
    // and of StringHash, which therefore agree with each other, but not with std::hash of a view.
    [[nodiscard]]
    constexpr std::uint64_t hash_bytes(const std::string_view text, std::uint64_t seed = 0) noexcept {
        using namespace details;
        const char* p = text.data();
        const std::size_t size = text.size();
        seed ^= mix(seed ^ HASH_SECRET[0], HASH_SECRET[1]);

        std::uint64_t a = 0;
        std::uint64_t b = 0;
        if (size <= 16) {
            if (size >= 4) {
                // Two to four overlapping 4-byte reads cover every byte.
                const std::size_t step = (size >> 3) << 2;
                a = read4(p) << 32 | read4(p + step);
                b = read4(p + size - 4) << 32 | read4(p + size - 4 - step);
            } else if (size > 0) {
                a = read3(p, size);
            }
        } else {
            std::size_t rest = size;
            if (rest > 48) {
                std::uint64_t lane1 = seed;
                std::uint64_t lane2 = seed;
                do {
                    seed = mix(read8(p) ^ HASH_SECRET[1], read8(p + 8) ^ seed);
                    lane1 = mix(read8(p + 16) ^ HASH_SECRET[2], read8(p + 24) ^ lane1);
                    lane2 = mix(read8(p + 32) ^ HASH_SECRET[3], read8(p + 40) ^ lane2);
                    p += 48;
                    rest -= 48;
                } while (rest > 48);
                seed ^= lane1 ^ lane2;
            }
            while (rest > 16) {
                seed = mix(read8(p) ^ HASH_SECRET[1], read8(p + 8) ^ seed);
                p += 16;
                rest -= 16;
            }
            // The last 16 bytes, overlapping what was already mixed when fewer remain.
            a = read8(p + rest - 16);
            b = read8(p + rest - 8);
        }

        a ^= HASH_SECRET[1];
        b ^= seed;
        multiply(a, b);
        return mix(a ^ HASH_SECRET[0] ^ size, b ^ HASH_SECRET[1]);
    }

    // Hashes anything that converts to std::string_view (CStrings of any capacity, std::string,
    // literals) alike, and is transparent: an unordered container of CStrings declared with
    // StringHash and std::equal_to<> can be searched by a std::string_view without building a key.
    struct StringHash final {
        using is_transparent = void;

        [[nodiscard]]
        constexpr std::size_t operator()(const std::string_view text) const noexcept {
            return static_cast<std::size_t>(hash_bytes(text));
        }
    };
}

// libstdc++ stores each element's hash in its unordered containers only for hashes it is told
// are slow, as it is for std::string's. Without that, a lookup rehashes the elements it passes,
// and maps of up to 20 elements are searched by comparing every key: MessageBus publishes and
// sends were up to 2x slower that way.
#ifdef __GLIBCXX__
template<>
struct std::__is_fast_hash<scoof::details::StringHash>: std::false_type {};
#endif
