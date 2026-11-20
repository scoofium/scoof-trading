#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "connect/ilp/error/IlpFailure.h"

namespace scoof::ilp::detail {
    // The protocol versions a server takes, from the body of its /settings (QuestDB's
    // "line.proto.support.versions" in its "config"): none named is the first alone, as a
    // server older than the versions after it says nothing of them. Nothing if the body is not
    // its JSON.
    [[nodiscard]]
    std::optional<std::vector<int>> taken_versions(std::string_view body);

    // Fills `failure` in with what the server says of an error, from its JSON body (its
    // "message", "code", "line" and "errorId"), or with the body as it is when it is not JSON.
    void read_error(std::string_view body, bool json, IlpFailure& failure);
}
