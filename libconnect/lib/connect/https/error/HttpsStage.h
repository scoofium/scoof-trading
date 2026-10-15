#pragma once

#include <cstdint>
#include <string_view>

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

    // Its name, for saying where a request failed.
    [[nodiscard]]
    constexpr std::string_view to_string(const HttpsStage stage) noexcept {
        switch (stage) {
            case HttpsStage::queued:        return "queued";
            case HttpsStage::resolve:       return "resolve";
            case HttpsStage::connect:       return "connect";
            case HttpsStage::tls_handshake: return "TLS handshake";
            case HttpsStage::write:         return "write";
            case HttpsStage::read:          return "read";
        }
        return "?";
    }
}
