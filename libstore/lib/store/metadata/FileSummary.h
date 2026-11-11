#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

#include "store/StoreError.h"
#include "store/metadata/ColumnSummary.h"
#include "store/metadata/FileMetadata.h"

namespace scoof::store {
    // What a Parquet file's footer says of it: its rows, its columns and what each costs, and
    // its key-value metadata, the instrument the file is of among them (InstrumentMetadata.h).
    // For seeing what a file holds without reading it, as scoof_inspector does.
    struct FileSummary final {
        std::int64_t rows = 0;
        int row_groups = 0;
        // What wrote it, as it says: "parquet-cpp-arrow version 22.0.0".
        std::string created_by{};
        std::vector<ColumnSummary> columns{};
        FileMetadata metadata{};
    };

    // The summary of the Parquet file at `path`, of its footer alone: none of its rows are
    // read. Fails as read_file_metadata() does.
    [[nodiscard]]
    std::expected<FileSummary, StoreError> read_file_summary(const std::filesystem::path& path);
}
