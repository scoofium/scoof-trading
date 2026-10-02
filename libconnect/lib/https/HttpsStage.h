#pragma once

namespace scoof::https {
    // The step a request was in.
    enum class HttpsStage {
        queued, // waiting for the requests ahead of it
        resolve,
        connect,
        tls_handshake,
        write,
        read,
    };
}
