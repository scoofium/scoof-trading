#pragma once

#include <cstdint>

namespace scoof::redis {
    // How encode() writes an optional field that has no value: left out, as a stream's entry,
    // which is written once, takes it; or as "", for a hash written over its earlier values,
    // which a field left out would keep. The decoders read either as no value.
    enum class Absent: std::uint8_t {
        omit,
        empty,
    };
}
