#pragma once

#include <string>

#include "live/bybit/QueryErrc.h"

namespace scoof::live::bybit {
    // Why an answer to a query of the account is nothing to go by.
    struct QueryError final {
        QueryErrc errc = QueryErrc::unreadable;
        std::string detail; // for people: the HTTP status, or Bybit's code and message
    };
}
