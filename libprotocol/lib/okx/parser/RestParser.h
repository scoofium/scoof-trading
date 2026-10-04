#pragma once

#include <expected>
#include <memory>
#include <string_view>
#include <vector>

#include "common/ParseError.h"
#include "okx/RestResponse.h"
#include "okx/msg/InstrumentInfo.h"

namespace scoof::okx {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the bodies of OKX's V5 REST responses, one method per endpoint. Does no IO; feed it
    // what the HTTP client received.
    //
    // A parser keeps its buffers between calls, so reuse one rather than make one per response.
    // Not thread-safe; give each thread its own.
    class RestParser final {
    public:
        RestParser();
        ~RestParser();

        RestParser(RestParser&&) noexcept;
        RestParser& operator=(RestParser&&) noexcept;

        RestParser(const RestParser&) = delete;
        RestParser& operator=(const RestParser&) = delete;

        // GET /api/v5/public/instruments, see instruments_target(). The result owns all its
        // data; nothing refers to `json`.
        [[nodiscard]]
        std::expected<RestResponse<std::vector<InstrumentInfo>>, ParseError> instruments(std::string_view json);

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
