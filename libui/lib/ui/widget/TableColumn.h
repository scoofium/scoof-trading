#pragma once

#include <string_view>

namespace scoof::ui {
    // A column of a Table: its header, and its share of the table's width, by its weight among
    // the columns'.
    struct TableColumn final {
        std::string_view header;
        float weight = 1.0f;
    };
}
