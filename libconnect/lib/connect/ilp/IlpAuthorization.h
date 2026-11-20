#pragma once

#include <string>

#include "connect/ilp/IlpOptions.h"

namespace scoof::ilp {
    // The Authorization header's value of `options`' credentials: its token as a Bearer one,
    // else its username and password as Basic; empty when it has none. What IlpClient sends, and
    // what a program sends with QuestDB's other endpoints, as /exec, to the same server.
    [[nodiscard]]
    std::string ilp_authorization(const IlpOptions& options);
}
