#pragma once

namespace scoof::ui {
    // A place windows are docked in: of dockspace(), for dock_side_by_side().
    struct DockId final {
        unsigned value = 0;

        friend bool operator==(const DockId&, const DockId&) = default;
    };
}
