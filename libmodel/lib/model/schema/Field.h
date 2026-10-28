#pragma once

#include <string_view>

namespace scoof {
    // One field of a type's Schema: its name, and what reads its value from an item. What the
    // value is, a Price<>, an InstrumentId, a time, text, or an std::optional of one, is what
    // `get` returns; each format writes and reads it as it does values of that type.
    template<typename Get>
    struct Field final {
        std::string_view name;
        Get get;
    };

    template<typename Get>
    Field(std::string_view, Get) -> Field<Get>;
}
