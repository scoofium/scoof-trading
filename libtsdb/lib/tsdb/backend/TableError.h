#pragma once

#include <string>

#include "tsdb/backend/TableErrc.h"

namespace scoof::tsdb {
    // Why a table was not made, and in words for people what the database said, or what failed
    // on the way to it.
    struct TableError final {
        TableErrc errc{};
        std::string detail{};
    };
}
