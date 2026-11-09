#pragma once

#include <string>
#include <string_view>

namespace scoof::ui {
    // A window of the frame's, to dock or float, while this lives: what is drawn meanwhile is
    // in it. Its name is its title, and the window it is: what follows "###" in it, if anything
    // does, is what it is known by, so that a window can be retitled and stay where it is.
    // False while it is not to be drawn into, as when collapsed or hidden behind a tab.
    class Panel final {
    public:
        explicit Panel(std::string_view name);

        Panel(const Panel&) = delete;
        Panel& operator=(const Panel&) = delete;
        ~Panel();

        [[nodiscard]]
        explicit operator bool() const noexcept {
            return _open;
        }

    private:
        bool _open;
    };
}
