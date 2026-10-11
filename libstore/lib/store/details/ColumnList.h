#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "store/details/ParquetRows.h"

namespace scoof::store::details {
    // The columns a reader reads, in the order ParquetRows takes them and names them by.
    struct ColumnList final {
        static constexpr std::size_t NONE = static_cast<std::size_t>(-1);

        std::vector<std::string> names;
        std::vector<ColumnKind> kinds;

        std::size_t add(std::string name, const ColumnKind kind) {
            names.push_back(std::move(name));
            kinds.push_back(kind);
            return names.size() - 1;
        }

        std::size_t add(const std::optional<std::string>& name, const ColumnKind kind) {
            return name ? add(*name, kind) : NONE;
        }
    };
}
