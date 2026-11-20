#pragma once

#include <string>

#include "connect/ilp/error/IlpErrc.h"

namespace scoof::ilp {
    // Why IlpBuffer refused a line.
    struct IlpError final {
        errc error{};
        // The table or column at fault, if it is one; else empty.
        std::string name{};
    };
}
