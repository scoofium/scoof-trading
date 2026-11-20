#pragma once

#include <string>

#include "quest/error/QuestErrc.h"

namespace scoof::quest {
    // Why an item was not written, and in words for people what refused it.
    struct QuestError final {
        QuestErrc errc{};
        std::string detail{};
    };
}
