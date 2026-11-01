#pragma once

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "model/domain/InstrumentId.h"
#include "store/recording/RecordedData.h"

namespace scoof::store {
    // How a recording is laid out on disk, the one place the recorder that writes it and the
    // backtest that reads it learn it from:
    //
    //   <root>/<instrument id>/<symbol>_<kind>_<period>.parquet  each kind of RecordedData
    //   <root>/<instrument id>/instruments_<saved>_<page>.json   the venue's instruments
    //
    // as "BTCUSDT-LINEAR.BYBIT/BTCUSDT-LINEAR_trades_20261101_10.parquet". The Parquet files
    // are PeriodFiles', of the types' schemas' columns; the JSON files are the bodies of the
    // venue's instruments request that listed the instrument, as it answered when a run of
    // the recorder began, a page a file from 1 on, which a venue's loader reads with
    // read_saved(). Each run's list is kept, named for the minute it was saved, UTC, as
    // "instruments_20261101_1507_1.json", so that a backtest of a day reads the instrument as
    // it was listed then, not as a later run found it: a tick size or a minimum size changes.
    // Recordings of before had one list, overwritten by each run, "instruments_1.json".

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

    // What the saved pages of the venue's instruments are named: "instruments_<saved>_<page>.json".
    inline constexpr std::string_view INSTRUMENTS_FILE = "instruments";

    // The minute a list of the venue's instruments was saved, UTC.
    using SavedAt = std::chrono::sys_time<std::chrono::minutes>;

    // What the name of a saved page of instruments says: when its list was saved, none for a
    // recording of before lists were dated, and which page of it the file is, from 1 on.
    struct InstrumentsPage final {
        std::optional<SavedAt> saved{};
        std::size_t page = 1;

        friend bool operator==(const InstrumentsPage&, const InstrumentsPage&) = default;
    };

    // The name of the `page`th page, from 1 on, of the list saved at `saved`.
    [[nodiscard]]
    inline std::string instruments_file_name(const SavedAt saved, const std::size_t page) {
        return std::format("{}_{:%Y%m%d_%H%M}_{}.json", INSTRUMENTS_FILE, saved, page);
    }

    // What `file`, a file's name without its directory, says of the page of instruments it is,
    // as instruments_file_name() names it, or as recordings of before named theirs,
    // "instruments_<page>.json"; nothing for any other.
    [[nodiscard]]
    inline std::optional<InstrumentsPage> parse_instruments_file_name(std::string_view file) noexcept {
        constexpr std::string_view EXTENSION = ".json";
        if (!file.starts_with(INSTRUMENTS_FILE) || !file.ends_with(EXTENSION)) {
            return std::nullopt;
        }
        file.remove_prefix(INSTRUMENTS_FILE.size());
        file.remove_suffix(EXTENSION.size());
        // The digits of the next part, after its '_'; nothing if it is none.
        const auto part = [&file]() -> std::optional<std::string_view> {
            if (file.size() < 2 || file.front() != '_') {
                return std::nullopt;
            }
            file.remove_prefix(1);
            const std::size_t end = std::min(file.find('_'), file.size());
            const std::string_view digits = file.substr(0, end);
            file.remove_prefix(end);
            if (digits.empty() || !std::ranges::all_of(digits, [](const char c) { return c >= '0' && c <= '9'; })) {
                return std::nullopt;
            }
            return digits;
        };
        const auto number = [](const std::string_view digits) {
            std::size_t value = 0;
            const auto [end, errc] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
            return errc == std::errc{} && end == digits.data() + digits.size() ? std::optional(value) : std::nullopt;
        };
        const auto first = part();
        if (!first) {
            return std::nullopt;
        }
        if (file.empty()) { // undated, of before
            const auto page = number(*first);
            return page && *page != 0 ? std::optional(InstrumentsPage{.page = *page}) : std::nullopt;
        }
        const auto time = part();
        const auto page_digits = part();
        if (first->size() != 8 || !time || time->size() != 4 || !page_digits || !file.empty()) {
            return std::nullopt;
        }
        const auto date = number(*first);
        const auto hhmm = number(*time);
        const auto page = number(*page_digits);
        if (!date || !hhmm || !page || *page == 0) {
            return std::nullopt;
        }
        const std::chrono::year_month_day day{std::chrono::year(static_cast<int>(*date / 10000)), std::chrono::month(static_cast<unsigned>(*date / 100 % 100)),
                                              std::chrono::day(static_cast<unsigned>(*date % 100))};
        if (!day.ok() || *hhmm / 100 >= 24 || *hhmm % 100 >= 60) {
            return std::nullopt;
        }
        return InstrumentsPage{.saved = std::chrono::sys_days(day) + std::chrono::hours(*hhmm / 100) + std::chrono::minutes(*hhmm % 100), .page = *page};
    }
}
