#pragma once

#include <expected>
#include <filesystem>
#include <memory>

#include <parquet/metadata.h>

#include "store/StoreError.h"
#include "store/metadata/FileMetadata.h"

namespace scoof::store::details {
    // The footer of the Parquet file at `path`, read alone: what read_file_metadata() and
    // read_file_summary() take what they say from. Fails as the file cannot be opened, or is
    // not a Parquet file.
    [[nodiscard]]
    std::expected<std::shared_ptr<parquet::FileMetaData>, StoreError> read_footer(const std::filesystem::path& path);

    // The key-value metadata `footer` holds, in its order.
    [[nodiscard]]
    FileMetadata key_values(const parquet::FileMetaData& footer);
}
