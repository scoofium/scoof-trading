#include "store/metadata/FileMetadata.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <memory>

#include <arrow/io/file.h>
#include <arrow/util/key_value_metadata.h>
#include <parquet/exception.h>
#include <parquet/file_reader.h>
#include <parquet/metadata.h>

#include "store/StoreErrc.h"

namespace scoof::store {
    std::expected<FileMetadata, StoreError> read_file_metadata(const std::filesystem::path& path) {
        auto file = arrow::io::ReadableFile::Open(path.string());
        if (!file.ok()) {
            return std::unexpected(StoreError{StoreErrc::open_failed, std::format("{}: {}", path.string(), file.status().ToString())});
        }
        // Parquet's reader of the footer alone throws for a file that is none of Parquet's,
        // where Arrow's, of the rows, returns a status.
        std::shared_ptr<parquet::FileMetaData> footer;
        try {
            footer = parquet::ReadMetaData(*file);
        } catch (const std::exception& error) {
            return std::unexpected(StoreError{StoreErrc::open_failed, std::format("{}: {}", path.string(), error.what())});
        }
        FileMetadata metadata;
        if (const auto& pairs = footer->key_value_metadata(); pairs) {
            metadata.reserve(static_cast<std::size_t>(pairs->size()));
            for (std::int64_t i = 0; i < pairs->size(); ++i) {
                metadata.emplace_back(pairs->key(i), pairs->value(i));
            }
        }
        return metadata;
    }
}
