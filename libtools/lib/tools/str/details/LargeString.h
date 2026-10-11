#pragma once

#include <cstdint>

#include "tools/str/details/StringControlBlock.h"

namespace scoof::details {
    struct LargeString final {
        static constexpr std::uint8_t TAG = 0xff;

        std::uint8_t tag = TAG;
        std::uint32_t size{}; // in what would be padding, so the size is read without the block
        StringControlBlock* block{};
    };
}
