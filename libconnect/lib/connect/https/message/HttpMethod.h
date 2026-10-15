#pragma once

#include <cstdint>
#include <string_view>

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

    // Its name as a request line writes it, for logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const HttpMethod method) noexcept {
        switch (method) {
            case HttpMethod::get:     return "GET";
            case HttpMethod::head:    return "HEAD";
            case HttpMethod::post:    return "POST";
            case HttpMethod::put:     return "PUT";
            case HttpMethod::patch:   return "PATCH";
            case HttpMethod::delete_: return "DELETE";
        }
        return "?";
    }
}
