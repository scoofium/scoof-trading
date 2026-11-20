#include "output/report/StampedLine.h"

#include <format>

namespace scoof::output {
    std::string stamped_line(const std::chrono::system_clock::time_point now, const std::string_view line) {
        return std::format("{:%F %T} {}", std::chrono::floor<std::chrono::seconds>(now), line);
    }
}
