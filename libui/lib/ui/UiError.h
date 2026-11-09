#pragma once

#include <string>

#include "ui/UiErrc.h"

namespace scoof::ui {
    // Why a window could not be opened.
    struct UiError final {
        UiErrc errc = UiErrc::platform_failed;
        std::string detail; // what failed, with GLFW's own description when it gave one
    };
}
