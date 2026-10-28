#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace scoof {
    // A field of a Schema whose value is an enum: as Field, with every enumerator it may take,
    // which a format reads back by the names their to_string() gives.
    template<typename Get, typename E, std::size_t N>
    struct EnumField final {
        std::string_view name;
        Get get;
        std::array<E, N> values;
    };

    template<typename Get, typename E, std::size_t N>
    EnumField(std::string_view, Get, std::array<E, N>) -> EnumField<Get, E, N>;
}
