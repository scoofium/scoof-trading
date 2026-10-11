#pragma once

#include "model/domain/Identifier.h"

namespace scoof::sim {
    // A stop order's trigger price was reached.
    struct MatchTrigger final {
        ClientOrderId id;
    };
}
