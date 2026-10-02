#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>

namespace scoof::details {
    // The heap block of a long string: this count, then the characters and a terminating NUL.
    // Shared by every copy of the string, which is immutable, and freed with the last one. The
    // size is kept by each holder (LargeString), so reading it never touches the block.
    class StringControlBlock final {
    public:
        // Throws std::bad_alloc, as any allocation does.
        [[nodiscard]]
        static StringControlBlock* create(const char* data, const std::size_t size) {
            void* const raw = ::operator new(sizeof(StringControlBlock) + size + 1);
            auto* const block = ::new (raw) StringControlBlock;
            char* const chars = chars_of(block);
            std::copy_n(data, size, chars);
            chars[size] = '\0';
            return block;
        }

        void retain() noexcept {
            // Only another holder can be copying it, and that holder keeps it alive meanwhile.
            _count.fetch_add(1, std::memory_order_relaxed);
        }

        // Frees the block when this was the last holder.
        void release() noexcept {
            // acq_rel: the last holder must see every other holder's reads finished before it frees.
            if (_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                this->~StringControlBlock();
                ::operator delete(this);
            }
        }

        [[nodiscard]]
        static const char* payload(const StringControlBlock* block) noexcept {
            return reinterpret_cast<const char*>(block + 1);
        }

    private:
        StringControlBlock() noexcept = default;

        [[nodiscard]]
        static char* chars_of(StringControlBlock* block) noexcept {
            return reinterpret_cast<char*>(block + 1);
        }

        std::atomic<std::size_t> _count{1};
    };

    // A string of up to CAPACITY characters, stored inline with its NUL.
    struct SmallString final {
        static constexpr std::size_t CAPACITY = 14;

        constexpr SmallString() noexcept = default;

        constexpr SmallString(const char* data, const std::size_t size) noexcept:
            size(static_cast<std::uint8_t>(size)) {
            std::copy_n(data, size, chars);
            chars[size] = '\0';
        }

        std::uint8_t size{}; // never LargeString::TAG
        char chars[CAPACITY + 1]{};
    };

    struct LargeString final {
        static constexpr std::uint8_t TAG = 0xff;

        std::uint8_t tag = TAG;
        std::uint32_t size{}; // in what would be padding, so the size is read without the block
        StringControlBlock* block{};
    };

    // An immutable string in 16 bytes: up to SmallString::CAPACITY characters inline, else a
    // pointer to a heap block shared, with an atomic count, by every copy. Copying a long string
    // costs one atomic increment, and copies may live on different threads.
    //
    // Which member is active is told by the first byte, the size of a small string or the tag of
    // a large one: both are the first member of a standard-layout struct, so it may be read
    // through either member (the common initial sequence rule).
    union RawBuffer {
        // Longer strings throw std::length_error: their size is kept in 32 bits.
        static constexpr std::size_t MAX_SIZE = std::numeric_limits<std::uint32_t>::max();

        constexpr RawBuffer() noexcept:
            small() {}

        RawBuffer(const char* data, const std::size_t size) {
            if (size <= SmallString::CAPACITY) {
                std::construct_at(&small, data, size);
                return;
            }
            if (size > MAX_SIZE) {
                throw std::length_error("CString longer than 4 GiB");
            }
            std::construct_at(&large, LargeString::TAG, static_cast<std::uint32_t>(size), StringControlBlock::create(data, size));
        }

        RawBuffer(const RawBuffer& other) noexcept {
            if (other.is_large()) {
                other.large.block->retain();
            }
            copy_bits(other);
        }

        RawBuffer(RawBuffer&& other) noexcept {
            copy_bits(other);
            std::construct_at(&other.small);
        }

        RawBuffer& operator=(const RawBuffer& other) noexcept {
            if (this == &other) {
                return *this; // copy_bits would construct a member from itself
            }

            // Retained before this releases, so assigning a copy of the same block keeps it alive.
            if (other.is_large()) {
                other.large.block->retain();
            }
            release();
            copy_bits(other);
            return *this;
        }

        RawBuffer& operator=(RawBuffer&& other) noexcept {
            if (this != &other) {
                release();
                copy_bits(other);
                std::construct_at(&other.small);
            }
            return *this;
        }

        ~RawBuffer() {
            release();
        }

        [[nodiscard]]
        bool is_large() const noexcept {
            return large.tag == LargeString::TAG;
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return is_large() ? large.size : small.size;
        }

        // NUL-terminated.
        [[nodiscard]]
        const char* data() const noexcept {
            return is_large() ? StringControlBlock::payload(large.block) : small.chars;
        }

    private:
        // Takes over other's value without touching any count. Always all 16 bytes at once: copied
        // field by field, a LargeString could be written with a 1-byte store of its tag that the
        // next 16-byte read of it then stalls on (store forwarding), as seen in a tight move loop.
        void copy_bits(const RawBuffer& other) noexcept {
            // Both members are trivially copyable and fill the union, so its bytes are the value.
            std::memcpy(static_cast<void*>(this), &other, sizeof(RawBuffer));
        }

        // Drops this holder's count; the value is left for the caller to overwrite.
        void release() noexcept {
            if (is_large()) {
                large.block->release();
            }
        }

        LargeString large;
        SmallString small;
    };

    static_assert(sizeof(RawBuffer) == 16);
}
