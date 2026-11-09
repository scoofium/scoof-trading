#pragma once

#include <algorithm>

namespace scoof::ui {
    // When a window draws: after something may have changed it, and not otherwise, so that one
    // left alone costs nothing. What changes it is input, a resize, or a frame that asks for
    // the next (request_frame()), as what moves by itself must.
    //
    // ImGui needs a few frames to settle after a change, as a window docked or a hover moving
    // shows only once the frame after has laid it out, so `settle_frames` are drawn after each.
    // Waiting for a change ends after a while even without one, and then a single frame is
    // drawn: of what is due by time alone, as ImGui's saving of its settings.
    class FramePacer final {
    public:
        explicit FramePacer(const unsigned settle_frames = 3) noexcept:
            _settle(std::max(settle_frames, 1u)),
            _left(_settle) {}

        // Whether to wait for a change before the next frame: none is due.
        [[nodiscard]]
        bool idle() const noexcept {
            return _left == 0;
        }

        // Something may have changed: input, or a resize.
        void changed() noexcept {
            _left = _settle;
        }

        // The wait ended with nothing changed: its time was up.
        void timed_out() noexcept {
            _left = std::max(_left, 1u);
        }

        // A frame was drawn; `more` if it asked for the next.
        void drawn(const bool more) noexcept {
            if (_left > 0) {
                --_left;
            }
            if (more) {
                _left = std::max(_left, 1u);
            }
        }

    private:
        unsigned _settle;
        unsigned _left; // frames still due; the first ones, of the window opening, too
    };
}
