#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::tsdb::questdb {
    // How QuestDB splits a table's rows into directories, by its designated timestamp.
    enum class Partition: std::uint8_t {
        hour,
        day,
        week,
        month,
        year,
    };

    // As QuestDB's PARTITION BY names it.
    [[nodiscard]]
    constexpr std::string_view to_string(const Partition partition) noexcept {
        switch (partition) {
            case Partition::hour:  return "HOUR";
            case Partition::day:   return "DAY";
            case Partition::week:  return "WEEK";
            case Partition::month: return "MONTH";
            case Partition::year:  return "YEAR";
        }
        return "?";
    }
}
