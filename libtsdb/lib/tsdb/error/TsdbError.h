#pragma once

#include <string>

#include "tsdb/error/TsdbErrc.h"

namespace scoof::tsdb {
    // Why an item was not written, and in words for people what refused it.
    struct TsdbError final {
        TsdbErrc errc{};
        std::string detail{};
    };
}
