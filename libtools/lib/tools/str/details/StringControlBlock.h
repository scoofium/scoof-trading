#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <new>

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
}
