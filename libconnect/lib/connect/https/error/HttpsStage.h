#pragma once

#include <cstdint>

namespace scoof::https {
    // The step a request was in.
    enum class HttpsStage: std::uint8_t {
        queued, // waiting for the requests ahead of it
        resolve,
        connect,
        tls_handshake,
        write,
        read,
    };
}
