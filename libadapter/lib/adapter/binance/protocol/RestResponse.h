#pragma once

#include <string>

namespace scoof::binance {
    // The body of a REST response: what was asked for, or Binance's refusal, {"code":-1121,
    // "msg":"Invalid symbol."}, which it sends with an HTTP status of 4XX, and some answers of
    // success with a code of 200. A response that parses may still be a refusal, so check
    // ok() before using `result`.
    template<typename T>
    struct RestResponse final {
        int code = 0;    // below zero for a refusal
        std::string msg; // why
        T result{};      // default-constructed unless ok()

        [[nodiscard]]
        bool ok() const noexcept {
            return code >= 0;
        }
    };
}
