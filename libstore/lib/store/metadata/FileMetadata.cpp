#include "store/metadata/FileMetadata.h"

#include "store/details/ParquetFooter.h"

namespace scoof::store {
    std::expected<FileMetadata, StoreError> read_file_metadata(const std::filesystem::path& path) {
        return details::read_footer(path).transform([](const auto& footer) { return details::key_values(*footer); });
    }
}
