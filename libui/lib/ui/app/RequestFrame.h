#pragma once

namespace scoof::ui {
    // Asks for a frame after this one though nothing else changes, from a frame, on the thread
    // that draws them: of what moves by itself, as a load's progress or an animation. A window
    // draws only after something changes; this is the change, for a frame.
    void request_frame() noexcept;
}
