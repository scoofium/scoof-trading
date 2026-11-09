#pragma once

namespace scoof::ui::details {
    // Whether a frame asked for the next since this was last asked, which it forgets.
    [[nodiscard]]
    bool take_frame_request() noexcept;
}
