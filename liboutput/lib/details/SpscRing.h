#pragma once

#include <atomic>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <algorithm>
#include <string_view>

namespace scoof::output::details {
    // Variable-length records passed from one producer thread to one consumer thread through a
    // byte buffer allocated once. Pushing copies the record in and is wait-free: no lock, no
    // system call, no allocation; when the buffer is full it fails rather than waits.
    //
    // Each record takes its length, 4 bytes, and its bytes, rounded up to 8. A record that does
    // not fit before the end of the buffer starts again at the front, after a marker.
    class SpscRing final {
    public:
        // `capacity` is rounded up to a power of two, of at least 64 bytes.
        explicit SpscRing(const std::size_t capacity):
            _capacity(std::bit_ceil(std::max<std::size_t>(capacity, 64))),
            _bytes(std::make_unique<std::byte[]>(_capacity)) {}

        SpscRing(const SpscRing&) = delete;
        SpscRing& operator=(const SpscRing&) = delete;

        // The longest record push() takes.
        [[nodiscard]]
        std::size_t max_record() const noexcept {
            return max_record_for(_capacity);
        }

        // The same for a ring made with `capacity`.
        [[nodiscard]]
        static constexpr std::size_t max_record_for(const std::size_t capacity) noexcept {
            return std::bit_ceil(std::max<std::size_t>(capacity, 64)) / 2 - HEADER;
        }

        // Producer only. Copies `record` in; false, changing nothing, when it does not fit now,
        // or is longer than max_record().
        bool push(const std::string_view record) noexcept {
            return push(std::span<const std::string_view>(&record, 1));
        }

        // Producer only. Copies `parts` in, one after another, as a single record: a header and
        // a payload, say, without first joining them.
        bool push(const std::span<const std::string_view> parts) noexcept {
            std::size_t length = 0;
            for (const std::string_view part: parts) {
                length += part.size();
            }
            if (length > max_record()) {
                return false;
            }
            const std::size_t size = padded(HEADER + length);
            std::uint64_t head = _head.load(std::memory_order_relaxed);
            const std::size_t offset = head & (_capacity - 1);
            const std::size_t to_end = _capacity - offset;
            const std::size_t needed = size + (to_end < size ? to_end : 0);
            if (head + needed - _cached_tail > _capacity) {
                _cached_tail = _tail.load(std::memory_order_acquire);
                if (head + needed - _cached_tail > _capacity) {
                    return false;
                }
            }
            if (to_end < size) {
                store_header(offset, WRAP); // the rest of the buffer is skipped
                head += to_end;
            }
            const std::size_t at = head & (_capacity - 1);
            store_header(at, static_cast<std::uint32_t>(length));
            std::byte* out = _bytes.get() + at + HEADER;
            for (const std::string_view part: parts) {
                std::memcpy(out, part.data(), part.size());
                out += part.size();
            }
            _head.store(head + size, std::memory_order_release);
            return true;
        }

        // Consumer only. Calls `read(std::string_view)` with each record pushed so far, oldest
        // first, then frees their space; returns how many. The views are valid only during the call.
        template<typename Read>
        std::size_t drain(Read&& read) {
            std::uint64_t tail = _tail.load(std::memory_order_relaxed);
            const std::uint64_t head = _head.load(std::memory_order_acquire);
            std::size_t count = 0;
            while (tail != head) {
                const std::size_t offset = tail & (_capacity - 1);
                const std::uint32_t length = load_header(offset);
                if (length == WRAP) {
                    tail += _capacity - offset;
                    continue;
                }
                read(std::string_view(reinterpret_cast<const char*>(_bytes.get() + offset + HEADER), length));
                tail += padded(HEADER + length);
                ++count;
            }
            _tail.store(tail, std::memory_order_release);
            return count;
        }

        // Consumer only: whether nothing is waiting.
        [[nodiscard]]
        bool empty() const noexcept {
            return _tail.load(std::memory_order_relaxed) == _head.load(std::memory_order_acquire);
        }

    private:
        static constexpr std::size_t HEADER = sizeof(std::uint32_t);
        static constexpr std::uint32_t WRAP = 0xFFFF'FFFF;

        static constexpr std::size_t padded(const std::size_t size) noexcept {
            return (size + 7) & ~std::size_t{7};
        }

        void store_header(const std::size_t offset, const std::uint32_t value) noexcept {
            std::memcpy(_bytes.get() + offset, &value, HEADER);
        }

        [[nodiscard]]
        std::uint32_t load_header(const std::size_t offset) const noexcept {
            std::uint32_t value = 0;
            std::memcpy(&value, _bytes.get() + offset, HEADER);
            return value;
        }

        // A cache line on the CPUs this runs on; std::hardware_destructive_interference_size
        // would make the layout depend on compiler flags.
        static constexpr std::size_t LINE = 64;

        const std::size_t _capacity;
        const std::unique_ptr<std::byte[]> _bytes;
        // Each side's position on a cache line of its own, with the producer's copy of the
        // consumer's, so that a push touches the consumer's line only when the buffer looks full.
        alignas(LINE) std::atomic<std::uint64_t> _head{0};
        std::uint64_t _cached_tail{0};
        alignas(LINE) std::atomic<std::uint64_t> _tail{0};
    };
}
