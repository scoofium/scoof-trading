#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>

#include "model/bar/BarType.h"
#include "model/instrument/Instrument.h"
#include "store/StoreError.h"
#include "store/metadata/FileSummary.h"

namespace scoof::inspector {
    // A Parquet file as its footer says it is, and the instrument its metadata holds.
    struct InspectedFile final {
        std::filesystem::path path;
        // Its size on disk, nothing if it could not be told.
        std::optional<std::uintmax_t> bytes{};
        std::expected<store::FileSummary, store::StoreError> summary;
        // Made back through the model's checks: nothing of a file written before files held
        // their instrument; the reason of the refusal of one that is not as written, or of the
        // file's, if its footer could not be read.
        std::expected<std::optional<Instrument>, store::StoreError> instrument;
        // Of a file of bars, as the downloader writes them, what bars they are: nothing of
        // another file, or one written before; the reason it is no bar type, or the file's.
        std::expected<std::optional<BarType>, store::StoreError> bar_type;
    };

    // The file at `path`, of its footer alone.
    [[nodiscard]]
    InspectedFile inspect_file(const std::filesystem::path& path);
}
