#pragma once

#include <cstdint>

namespace scoof {
    template <std::uint8_t MAX>
    class StaticString final {
    public:

    private:
        std::uint8_t _size;
        char _data[MAX];
    };
}