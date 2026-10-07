#pragma once

#include <cstdint>

namespace scoof::https {
    enum class HttpMethod: std::uint8_t {
        get,
        head,
        post,
        put,
        patch,
        delete_,
    };

    // True for the methods a server must be able to receive twice (RFC 9110, 9.2.2): only
    // these are retried when a kept-alive connection turns out to be closed.
    [[nodiscard]]
    constexpr bool is_idempotent(const HttpMethod method) noexcept {
        return method == HttpMethod::get || method == HttpMethod::head || method == HttpMethod::put || method == HttpMethod::delete_;
    }
}
