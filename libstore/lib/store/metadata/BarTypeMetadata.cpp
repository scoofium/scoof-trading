#include "store/metadata/BarTypeMetadata.h"

#include <format>
#include <string>

#include "store/StoreErrc.h"

namespace scoof::store {
    FileMetadata bar_type_metadata(const BarType& bar_type) {
        return FileMetadata{{std::string(BAR_TYPE_METADATA_KEY), bar_type.to_string()}};
    }

    std::expected<std::optional<BarType>, StoreError> bar_type_from_metadata(const FileMetadata& metadata) {
        const auto text = metadata_value(metadata, BAR_TYPE_METADATA_KEY);
        if (!text) {
            return std::nullopt;
        }
        const auto bar_type = BarType::from(*text);
        // Read back as it was written, or it is not as written: a step of leading zeros, say,
        // which BarType::from() takes, would not compare with the rows' column.
        if (!bar_type || bar_type->to_string() != *text) {
            return std::unexpected(StoreError{StoreErrc::invalid_value, std::format("{}: '{}' is no bar type, as BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL", BAR_TYPE_METADATA_KEY, *text)});
        }
        return bar_type;
    }

    std::expected<std::optional<BarType>, StoreError> read_bar_type(const std::filesystem::path& path) {
        const auto metadata = read_file_metadata(path);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        return bar_type_from_metadata(*metadata);
    }
}
