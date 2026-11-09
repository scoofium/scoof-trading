#pragma once

#include <string_view>

#include "ui/style/Colour.h"

namespace scoof::ui {
    // A line of text, as it is: no format of ImGui's is read in it.
    void text(std::string_view line);
    void text(Colour colour, std::string_view line);
    // Text broken into lines at the window's width.
    void text_wrapped(std::string_view text);
    // Text of what can be done, rather than of what is: in the faint colour of the style.
    void text_faint(std::string_view line);
}
