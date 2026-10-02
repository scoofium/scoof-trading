#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>

namespace scoof::details {
    // The heap block of a long string: this header, then the characters and a terminating NUL.
    // Shared by every copy of the string, which is immutable, and freed with the last one.
    class StringControlBlock final {
    public:
        // Throws std::bad_alloc, as any allocation does.
        [[nodiscard]]
        static StringControlBlock* create(const char* data, const std::size_t size) {
            void* const raw = ::operator new(sizeof(StringControlBlock) + size + 1);
            auto* const block = ::new (raw) StringControlBlock(size);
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
        std::size_t size() const noexcept {
            return _size;
        }

        [[nodiscard]]
        static const char* payload(const StringControlBlock* block) noexcept {
            return reinterpret_cast<const char*>(block + 1);
        }

    private:
        explicit StringControlBlock(const std::size_t size) noexcept:
            _size(size) {}

        [[nodiscard]]
        static char* chars_of(StringControlBlock* block) noexcept {
            return reinterpret_cast<char*>(block + 1);
        }

        std::size_t _size;
        std::atomic<std::uint32_t> _count{1};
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
        constexpr RawBuffer() noexcept:
            small() {}

        RawBuffer(const char* data, const std::size_t size) {
            if (size <= SmallString::CAPACITY) {
                std::construct_at(&small, data, size);
            } else {
                std::construct_at(&large, LargeString::TAG, StringControlBlock::create(data, size));
            }
        }

        RawBuffer(const RawBuffer& other) noexcept {
            copy_from(other);
        }

        RawBuffer(RawBuffer&& other) noexcept {
            take_from(other);
        }

        RawBuffer& operator=(const RawBuffer& other) noexcept {
            if (this != &other) {
                // Retained by copy_from before this releases, in case both share a block.
                const RawBuffer old(std::move(*this));
                copy_from(other);
            }
            return *this;
        }

        RawBuffer& operator=(RawBuffer&& other) noexcept {
            if (this != &other) {
                release();
                take_from(other);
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
            return is_large() ? large.block->size() : small.size;
        }

        // NUL-terminated.
        [[nodiscard]]
        const char* data() const noexcept {
            return is_large() ? StringControlBlock::payload(large.block) : small.chars;
        }

    private:
        void copy_from(const RawBuffer& other) noexcept {
            if (other.is_large()) {
                other.large.block->retain();
                std::construct_at(&large, other.large);
            } else {
                std::construct_at(&small, other.small);
            }
        }

        // Leaves `other` empty, whichever kind it was.
        void take_from(RawBuffer& other) noexcept {
            if (other.is_large()) {
                std::construct_at(&large, other.large);
            } else {
                std::construct_at(&small, other.small);
            }
            std::construct_at(&other.small);
        }

        void release() noexcept {
            if (is_large()) {
                large.block->release();
                std::construct_at(&small);
            }
        }

        LargeString large;
        SmallString small;
    };

    static_assert(sizeof(RawBuffer) == 16);
}
