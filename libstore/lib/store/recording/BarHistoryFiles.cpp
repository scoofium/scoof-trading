#include "store/recording/BarHistoryFiles.h"

#include <algorithm>
#include <format>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "store/StoreErrc.h"
#include "store/recording/BarHistoryLayout.h"
#include "store/recording/PeriodName.h"

namespace scoof::store {
    std::expected<BarHistoryFiles, StoreError> find_bar_history(const std::filesystem::path& directory, const InstrumentId& instrument, const BarSpecification& bars,
                                                                const RecordingRange& range) {
        std::error_code error;
        std::filesystem::directory_iterator entries(directory, error);
        if (error) {
            return std::unexpected(StoreError{StoreErrc::open_failed, std::format("{}: {}", directory.string(), error.message())});
        }
        const std::string name = bar_history_name(instrument, bars);
        std::vector<std::pair<PeriodName, std::filesystem::path>> found;
        BarHistoryFiles files;
        for (const std::filesystem::directory_entry& entry: entries) {
            if (!entry.is_regular_file(error)) {
                continue;
            }
            const std::string file = entry.path().filename().string();
            // A .part is told as its file would be named once complete.
            constexpr std::string_view PART = ".part";
            const bool part = std::string_view(file).ends_with(PART);
            const std::string_view complete = part ? std::string_view(file).substr(0, file.size() - PART.size()) : std::string_view(file);
            const auto period = parse_period_file_name(complete, name);
            if (!period || (range.from && period->begin < *range.from) || (range.until && period->begin >= *range.until)) {
                continue;
            }
            if (part) {
                files.incomplete.push_back(entry.path());
            } else {
                found.emplace_back(*period, entry.path());
            }
        }
        std::ranges::sort(found, {}, &std::pair<PeriodName, std::filesystem::path>::first);
        for (auto& [period, path]: found) {
            files.days.push_back(std::move(path));
        }
        std::ranges::sort(files.incomplete);
        return files;
    }
}
