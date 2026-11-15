#pragma once

#include <chrono>
#include <expected>
#include <filesystem>
#include <optional>
#include <vector>

#include "model/domain/InstrumentId.h"
#include "store/StoreError.h"
#include "store/recording/RecordedData.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::store {
    // The periods of a recording asked for: those that start at `from` or after, and before
    // `until`, either open if not given. Periods divide a day, from its start on, so that a
    // range of whole days takes whole files, none cut.
    struct RecordingRange final {
        std::optional<std::chrono::sys_time<std::chrono::minutes>> from{};
        std::optional<std::chrono::sys_time<std::chrono::minutes>> until{};
    };

    // The files of one instrument's recording, as RecordingLayout.h lays them out, found in its
    // directory: each kind's in the order of their periods, which is the order of their items.
    struct RecordingFiles final {
        std::vector<std::filesystem::path> trades{};
        std::vector<std::filesystem::path> quotes{};
        std::vector<std::filesystem::path> books{};
        std::vector<std::filesystem::path> funding{};
        std::vector<std::filesystem::path> liquidations{};
        // The saved pages of the venue's instruments, in their order, of the list the replay
        // starts under (see find_recording()); none if none were saved.
        std::vector<std::filesystem::path> instruments{};
        // When that list was saved; none for an undated one, of a recording of before.
        std::optional<SavedAt> instruments_saved{};
        // Files of the range still a .part, left out: a recording under way, or one cut short,
        // whose footer was never written.
        std::vector<std::filesystem::path> incomplete{};

        // The files of `data`.
        [[nodiscard]]
        const std::vector<std::filesystem::path>& of(RecordedData data) const noexcept;

        // Whether there is no Parquet file at all.
        [[nodiscard]]
        bool empty() const noexcept {
            return trades.empty() && quotes.empty() && books.empty() && funding.empty() && liquidations.empty();
        }
    };

    // The files of the recording of `instrument` in `directory`, of the periods `range` asks
    // for; anything else in it is left alone. Of its saved lists of instruments, one a run of
    // the collector, the one the replay starts under: the newest saved before the first period
    // of the range ends (at the next period's start, or an hour after its own when it is the
    // only one), so that one a run saved as it began recording that period counts; or
    // the oldest, when every list is later; or the newest, when there is no Parquet file. Fails
    // if `directory` is not a directory that can be read.
    [[nodiscard]]
    std::expected<RecordingFiles, StoreError> find_recording(const std::filesystem::path& directory, const InstrumentId& instrument, const RecordingRange& range = {});
}
