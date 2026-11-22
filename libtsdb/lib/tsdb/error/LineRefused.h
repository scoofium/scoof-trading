#pragma once

#include <string>
#include <system_error>

#include "connect/ilp/error/IlpError.h"
#include "tsdb/error/TsdbError.h"

namespace scoof::tsdb {
    // A line the buffer refused, as the writers of rows and books tell it: why, and of which
    // column or table, when it said.
    [[nodiscard]]
    inline TsdbError line_refused(const ilp::IlpError& error) {
        const std::error_code code = error.error;
        return {.errc = TsdbErrc::line_refused, .detail = error.name.empty() ? code.message() : code.message() + ": " + error.name};
    }
}
