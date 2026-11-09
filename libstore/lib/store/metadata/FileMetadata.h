#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "store/StoreError.h"

namespace scoof::store {
    // A Parquet file's key-value metadata, as its footer keeps it: strings, in the order they
    // were written. Of what libstore writes, that of ParquetWriterOptions::metadata, as an
    // instrument's (InstrumentMetadata.h), and Arrow's own: its schema, under "ARROW:schema".
    using FileMetadata = std::vector<std::pair<std::string, std::string>>;

    // The value of `key` in `metadata`, the first if there are several; nothing if none.
    [[nodiscard]]
    inline std::optional<std::string_view> metadata_value(const FileMetadata& metadata, const std::string_view key) noexcept {
        for (const auto& [name, value]: metadata) {
            if (name == key) {
                return value;
            }
        }
        return std::nullopt;
    }

    // The metadata of the Parquet file at `path`, of its footer alone: none of its rows are
    // read. Fails as the file cannot be opened, or is not a Parquet file.
    [[nodiscard]]
    std::expected<FileMetadata, StoreError> read_file_metadata(const std::filesystem::path& path);
}
