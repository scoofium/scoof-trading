#pragma once

#include <chrono>
#include <string>

namespace scoof::bybit {
    // The body of a V5 REST response. Bybit rejects a request with a non-zero ret_code, which
    // ret_msg explains, and no result: a response that parses may still be a rejection, so
    // check ok() before using `result`.
    template<typename T>
    struct RestResponse final {
        int ret_code = 0;
        std::string ret_msg;
        std::chrono::milliseconds time{}; // the server's
        T result{};                       // default-constructed unless ok()

        [[nodiscard]]
        bool ok() const noexcept {
            return ret_code == 0;
        }
    };
}
