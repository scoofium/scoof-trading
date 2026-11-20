#pragma once

#include <string>

namespace scoof::okx {
    // The body of a V5 REST response. OKX rejects a request with a non-zero code, which msg
    // explains, and no data: a response that parses may still be a rejection, so check ok()
    // before using `data`.
    template<typename T>
    struct RestResponse final {
        int code = 0;
        std::string msg;
        T data{}; // default-constructed unless ok(), but for the trading endpoints'

        [[nodiscard]]
        bool ok() const noexcept {
            return code == 0;
        }
    };
}
