#pragma once

#include <span>
#include <string_view>

#include "ui/widget/TableColumn.h"

namespace scoof::ui {
    // A table of rows of `columns` while this lives, its headers kept in sight as it scrolls,
    // the rest of the window high. A row is begun with next_row(), each of its cells with
    // next_cell(). False while it is not to be drawn into, as when the window is too small:
    // then nothing is to be drawn in it.
    class Table final {
    public:
        Table(std::string_view id, std::span<const TableColumn> columns);

        Table(const Table&) = delete;
        Table& operator=(const Table&) = delete;
        ~Table();

        [[nodiscard]]
        explicit operator bool() const noexcept {
            return _open;
        }

        void next_row();
        void next_cell();

    private:
        bool _open = false;
    };
}
