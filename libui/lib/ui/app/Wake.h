#pragma once

namespace scoof::ui {
    // Wakes the open window from any thread, as something it shows changed there: data loaded
    // or come in. It draws a frame, and those that settle a change, rather than going on
    // waiting for input (FramePacer). Nothing if no window is open, or once it is closing, so
    // that a thread may call it whenever it likes, the window gone or not.
    void wake() noexcept;
}
