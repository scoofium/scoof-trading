#pragma once

#include <cstdint>

namespace scoof::ilp {
    // The version of InfluxDB Line Protocol written, as QuestDB numbers them: each takes all
    // that the ones before it do.
    enum class IlpVersion: std::uint8_t {
        // Text only, as InfluxDB writes it.
        v1 = 1,
        // QuestDB 9.0: doubles in binary, exact, and arrays of them.
        v2 = 2,
        // QuestDB 9.2: decimals, exact, in binary.
        v3 = 3,
    };
}
