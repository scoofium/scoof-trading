#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <system_error>

#include "connect/ilp/error/IlpErrc.h"

namespace scoof::ilp {
    // Why a batch an IlpClient sent was lost, after any retries.
    struct IlpFailure final {
        // One of errc, from unreachable on.
        std::error_code error{};
        // Why the server could not be reached: one of https::errc, for logging; empty when it was.
        std::error_code cause{};
        // The HTTP status the server answered with; 0 when it did not.
        unsigned status{0};
        // What the server said of it, for people: its JSON error's message, or the body as it is,
        // cut short past 1 KiB.
        std::string message{};
        // The server's code of the error, and the id it logged it under, if it gave them.
        std::string code{};
        std::string error_id{};
        // The line of the batch it refused, from 1, if it said.
        std::optional<std::int64_t> line{};
        // The lines lost with the batch.
        std::size_t rows{0};
    };
}
