#pragma once

#include "model/domain/Identifier.h"

namespace scoof::sim {
    // What an immediate-or-cancel or fill-or-kill order could not fill at once, canceled.
    struct MatchCancel final {
        ClientOrderId id;
    };
}
