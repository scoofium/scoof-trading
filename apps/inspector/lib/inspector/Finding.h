#pragma once

#include <string>

#include "inspector/FindingKind.h"

namespace scoof::inspector {
    // One thing of a directory's files that does not hold together.
    struct Finding final {
        FindingKind kind = FindingKind::unreadable;
        // The file's name, without its directory: the first of them, of a finding of several.
        std::string file{};
        // What of it, for people: the error, or what changed, or how many files.
        std::string detail{};
    };
}
