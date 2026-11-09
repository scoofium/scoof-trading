#pragma once

#include <string_view>

namespace scoof::ui {
    // A button of the height of text, as of a toolbar: true the frame it is clicked.
    [[nodiscard]]
    bool small_button(std::string_view label);

    // What is drawn next goes on the line of what was drawn last.
    void same_line();

    // A line that is selected or not, as of a list, the whole row of a table's when in one:
    // true the frame it is clicked. Its label is its id among the items of its scope (IdScope).
    [[nodiscard]]
    bool selectable(std::string_view label, bool selected);

    // Shows `text` by the mouse while it is over what was drawn last.
    void tooltip(std::string_view text);
}
