#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string_view>

#include "model/bar/BarType.h"
#include "store/StoreError.h"
#include "store/metadata/FileMetadata.h"

namespace scoof::store {
    // The bar type of a Parquet file of bars, in its metadata, so that the file says what bars
    // it holds whatever it is named, a file of no rows too: one key, its value as
    // BarType::to_string() writes it, as every row's bar_type column holds it.
    //
    //   scoof.bars.type   BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL
    //
    // Beside the instrument's keys (InstrumentMetadata.h), which say what the bars are of.
    inline constexpr std::string_view BAR_TYPE_METADATA_KEY = "scoof.bars.type";

    // `bar_type` as metadata, for ParquetWriterOptions::metadata.
    [[nodiscard]]
    FileMetadata bar_type_metadata(const BarType& bar_type);

    // The bar type `metadata` holds; nothing if it holds none, as a file written before bar
    // types were, or one of no bars. Fails for a value that is no bar type, naming the key.
    [[nodiscard]]
    std::expected<std::optional<BarType>, StoreError> bar_type_from_metadata(const FileMetadata& metadata);

    // Of the Parquet file at `path`, of its footer alone; fails too as read_file_metadata() does.
    [[nodiscard]]
    std::expected<std::optional<BarType>, StoreError> read_bar_type(const std::filesystem::path& path);
}
