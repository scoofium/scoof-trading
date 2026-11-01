#pragma once

#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <string>

#include "model/domain/InstrumentId.h"
#include "store/recording/RecordedData.h"

namespace scoof::store {
    // How a recording is laid out on disk, the one place the recorder that writes it and the
    // backtest that reads it learn it from:
    //
    //   <root>/<instrument id>/<symbol>_<kind>_<period>.parquet  each kind of RecordedData
    //   <root>/<instrument id>/instruments_<page>.json           the venue's instruments
    //
    // as "BTCUSDT-LINEAR.BYBIT/BTCUSDT-LINEAR_trades_20261101_10.parquet". The Parquet files
    // are PeriodFiles', of the types' schemas' columns; the JSON files are the bodies of the
    // venue's instruments request that listed the instrument, as it answered when the
    // recording began, a page a file from 1 on, which a venue's loader reads with
    // read_saved().

    // The directory of `instrument`'s recording under `root`.
    [[nodiscard]]
    inline std::filesystem::path recording_directory(const std::filesystem::path& root, const InstrumentId& instrument) {
        return root / std::string(instrument.value());
    }

    // The instrument a recording's directory is of, by its name; nothing if its name is no id.
    [[nodiscard]]
    inline std::optional<InstrumentId> recording_instrument(const std::filesystem::path& directory) {
        std::filesystem::path name = directory.filename();
        if (name.empty()) { // given with a separator at its end
            name = directory.parent_path().filename();
        }
        return InstrumentId::from(name.string());
    }

    // What the names of the files of `data` of `instrument` start with, before their period.
    [[nodiscard]]
    inline std::string recording_name(const InstrumentId& instrument, const RecordedData data) {
        return std::format("{}_{}", instrument.symbol(), file_kind(data));
    }

    // What the saved pages of the venue's instruments are named: "instruments_<page>.json".
    inline constexpr std::string_view INSTRUMENTS_FILE = "instruments";

    // The name of the `page`th of them, from 1 on.
    [[nodiscard]]
    inline std::string instruments_file_name(const std::size_t page) {
        return std::format("{}_{}.json", INSTRUMENTS_FILE, page);
    }
}
