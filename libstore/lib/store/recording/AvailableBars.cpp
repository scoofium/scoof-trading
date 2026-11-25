#include "store/recording/AvailableBars.h"

#include <algorithm>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "store/StoreErrc.h"
#include "store/recording/BarHistoryLayout.h"
#include "store/recording/PeriodName.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::store {
    namespace {
        // The specification of the bars `file` is a day of, of `instrument`, and the day; nothing
        // for a file of anything else. A specification holds no '_', so it ends at the next.
        [[nodiscard]]
        std::optional<std::pair<BarSpecification, std::chrono::sys_days>> day_of_bars(const std::string_view file, const InstrumentId& instrument) {
            const std::string prefix = std::format("{}_bars_", instrument.symbol());
            if (!file.starts_with(prefix)) {
                return std::nullopt;
            }
            const std::string_view rest = file.substr(prefix.size());
            const auto spec = BarSpecification::from(rest.substr(0, rest.find('_')));
            if (!spec) {
                return std::nullopt;
            }
            // Named as bar_history_file() names it, or it is no day of these bars.
            const auto period = parse_period_file_name(file, bar_history_name(instrument, *spec));
            if (!period) {
                return std::nullopt;
            }
            return std::pair{*spec, std::chrono::floor<std::chrono::days>(period->begin)};
        }
    }

    std::expected<std::vector<AvailableBars>, StoreError> find_available_bars(const std::filesystem::path& root) {
        std::error_code error;
        std::filesystem::directory_iterator directories(root, error);
        if (error) {
            return std::unexpected(StoreError{StoreErrc::open_failed, std::format("{}: {}", root.string(), error.message())});
        }
        // By instrument id and the specification's name, the order they are given in: each one's
        // instrument and specification, and its days, a day's second file the same day.
        struct Found final {
            InstrumentId instrument;
            BarSpecification bars;
            std::set<std::chrono::sys_days> days;
        };
        std::map<std::pair<std::string, std::string>, Found> found;
        for (const std::filesystem::directory_entry& directory: directories) {
            if (!directory.is_directory(error)) {
                continue;
            }
            const auto instrument = recording_instrument(directory.path());
            if (!instrument) {
                continue;
            }
            std::filesystem::directory_iterator files(directory.path(), error);
            if (error) {
                continue; // a directory that cannot be read has no bars to show
            }
            for (const std::filesystem::directory_entry& entry: files) {
                if (!entry.is_regular_file(error)) {
                    continue;
                }
                const auto day = day_of_bars(entry.path().filename().string(), *instrument);
                if (!day) {
                    continue;
                }
                const auto& [spec, date] = *day;
                // Whether it was found before or not, the day is one of its days.
                Found& bars = found.try_emplace(std::pair{std::string(instrument->value()), spec.to_string()}, Found{.instrument = *instrument, .bars = spec, .days = {}}).first->second;
                bars.days.insert(date); // a day's second file is the same day
            }
        }
        std::vector<AvailableBars> out;
        out.reserve(found.size());
        for (const auto& [key, bars]: found) {
            out.push_back(AvailableBars{.instrument = bars.instrument, .bars = bars.bars, .days = bars.days.size(), .first = *bars.days.begin(), .last = *bars.days.rbegin()});
        }
        return out;
    }
}
