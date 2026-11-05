#pragma once

#include <chrono>
#include <filesystem>
#include <format>
#include <string>

#include "model/bar/BarSpecification.h"
#include "model/domain/InstrumentId.h"
#include "store/recording/PeriodName.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::store {
    // How a venue's bars of the past are laid out on disk, a file for each day of each bars:
    //
    //   <root>/<instrument id>/<symbol>_bars_<specification>_<YYYYMMDD>_00.parquet
    //
    // as "BTCUSDT-LINEAR.BYBIT/BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261101_00.parquet", which is
    // beside a recording of the instrument under the same root, and named as its files are, so
    // that parse_period_file_name() reads the day back. A file holds the bars that open on its
    // day, UTC. Kept here, where a reader of them can learn it too, so that it and what writes
    // them agree.

    // What the names of the files of `bars` of `instrument` start with, before their day.
    [[nodiscard]]
    inline std::string bar_history_name(const InstrumentId& instrument, const BarSpecification& bars) {
        return std::format("{}_bars_{}", instrument.symbol(), bars.to_string());
    }

    // The file of the bars of `instrument` that open on `day`.
    [[nodiscard]]
    inline std::filesystem::path bar_history_file(const std::filesystem::path& root, const InstrumentId& instrument, const BarSpecification& bars,
                                                  const std::chrono::sys_days day) {
        const PeriodName period{.begin = std::chrono::sys_time<std::chrono::minutes>(day)};
        return recording_directory(root, instrument) / period_file_name(bar_history_name(instrument, bars), period, true);
    }
}
