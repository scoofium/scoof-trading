#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::inspector {
    // What does not hold together in a directory of Parquet files.
    enum class FindingKind: std::uint8_t {
        unreadable,         // a file whose footer cannot be read: no Parquet file, or cut short
        refused_instrument, // a file whose metadata holds an instrument the model refuses
        unfinished,         // a .part, left by a writer that did not close it: a crash, or one still writing
        no_instrument,      // files written before files held their instrument
        other_instrument,   // a file of another instrument than its directory is named for
        instrument_changed, // a file whose instrument is not as the one before it lists it
    };

    // In words, for the report.
    [[nodiscard]]
    constexpr std::string_view to_string(const FindingKind kind) noexcept {
        switch (kind) {
            case FindingKind::unreadable:         return "unreadable";
            case FindingKind::refused_instrument: return "refused instrument";
            case FindingKind::unfinished:         return "unfinished";
            case FindingKind::no_instrument:      return "no instrument";
            case FindingKind::other_instrument:   return "other instrument";
            case FindingKind::instrument_changed: return "instrument changed";
        }
        return "?";
    }

    // Whether it is a fault of the files, which a backtest of them would fail on, rather than
    // what is worth knowing of them: the program then exits 1.
    [[nodiscard]]
    constexpr bool is_failure(const FindingKind kind) noexcept {
        return kind == FindingKind::unreadable || kind == FindingKind::refused_instrument;
    }
}
