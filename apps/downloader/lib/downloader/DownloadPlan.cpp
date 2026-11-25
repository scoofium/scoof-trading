#include "downloader/DownloadPlan.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <string>
#include <system_error>
#include <utility>

#include "cli/OptionValues.h"
#include "model/domain/InstrumentId.h"
#include "store/recording/BarHistoryLayout.h"

namespace scoof::downloader {
    namespace {
        // The instruments `options` ask for, read, each as often as it is given.
        [[nodiscard]]
        std::expected<std::vector<InstrumentId>, cli::OptionError> instruments_of(const DownloaderOptions& options, const std::string_view default_instrument) {
            std::vector<std::string_view> ids(options.instruments.begin(), options.instruments.end());
            if (ids.empty()) {
                ids.push_back(default_instrument);
            }
            std::vector<InstrumentId> out;
            out.reserve(ids.size());
            for (const std::string_view id: ids) {
                const auto instrument = InstrumentId::from(id);
                if (!instrument) {
                    return std::unexpected(cli::invalid("--instrument", id, "no instrument id, as BTCUSDT-LINEAR.BYBIT"));
                }
                out.push_back(*instrument);
            }
            return out;
        }

        // Whether `file` is there. One that cannot be looked at is taken not to be: fetching it
        // costs little, and writing it says what is wrong, if anything is.
        bool file_there(const std::filesystem::path& file) {
            std::error_code failed;
            const bool there = std::filesystem::exists(file, failed);
            return there && !failed;
        }
    }

    std::expected<DownloadPlan, cli::OptionError> plan_download(const DownloaderOptions& options, const std::string_view default_instrument, const std::chrono::sys_days today) {
        const auto instruments = instruments_of(options, default_instrument);
        if (!instruments) {
            return std::unexpected(instruments.error());
        }
        const std::chrono::sys_days yesterday = today - std::chrono::days(1);
        if (options.from > yesterday) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::invalid_value,
                                                    std::format("--from {:%F}: that day is not over yet, and the last that is is {:%F}", options.from, yesterday)});
        }

        DownloadPlan plan{.instruments = *instruments};
        plan.last = options.to ? std::min(*options.to, yesterday) : yesterday;
        for (const InstrumentId& instrument: *instruments) {
            for (const BarSpecification& bars: options.bars) {
                for (std::chrono::sys_days day = options.from; day <= plan.last; day += std::chrono::days(1)) {
                    auto file = store::bar_history_file(options.out, instrument, bars, day);
                    if (file_there(file)) {
                        ++plan.already;
                    } else {
                        plan.days.push_back(DayDownload{.bar_type = BarType(instrument, bars), .day = day, .file = std::move(file)});
                    }
                }
            }
        }
        return plan;
    }
}
