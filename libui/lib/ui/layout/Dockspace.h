#pragma once

#include "ui/layout/DockId.h"

namespace scoof::ui {
    // A dockspace over the main viewport's work area, what bars along its edges leave of it:
    // where windows are docked, each frame's first window after the bars. Its middle is see-
    // through, so that what is drawn behind shows where nothing is docked. Its id, for laying
    // windows out in it with dock_side_by_side(). Needs ContextOptions::docking.
    DockId dockspace();
}
