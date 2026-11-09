#include "ui/widget/Table.h"

#include <string>

#include <imgui.h>

namespace scoof::ui {
    Table::Table(const std::string_view id, const std::span<const TableColumn> columns) {
        constexpr ImGuiTableFlags FLAGS = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV;
        _open = ImGui::BeginTable(std::string(id).c_str(), static_cast<int>(columns.size()), FLAGS);
        if (!_open) {
            return;
        }
        ImGui::TableSetupScrollFreeze(0, 1);
        for (const TableColumn& column: columns) {
            ImGui::TableSetupColumn(std::string(column.header).c_str(), ImGuiTableColumnFlags_WidthStretch, column.weight);
        }
        ImGui::TableHeadersRow();
    }

    Table::~Table() {
        if (_open) {
            ImGui::EndTable(); // only of a table begun, unlike a window
        }
    }

    void Table::next_row() {
        ImGui::TableNextRow();
    }

    void Table::next_cell() {
        static_cast<void>(ImGui::TableNextColumn()); // false of a cell out of sight, which is drawn all the same
    }
}
