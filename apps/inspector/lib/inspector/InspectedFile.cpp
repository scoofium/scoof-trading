#include "inspector/InspectedFile.h"

#include <system_error>
#include <utility>

#include "store/metadata/InstrumentMetadata.h"

namespace scoof::inspector {
    InspectedFile inspect_file(const std::filesystem::path& path) {
        auto summary = store::read_file_summary(path);
        auto instrument = summary ? store::instrument_from_metadata(summary->metadata) : std::unexpected(summary.error());
        std::error_code error;
        const std::uintmax_t bytes = std::filesystem::file_size(path, error);
        return InspectedFile{
            .path = path,
            .bytes = error ? std::nullopt : std::optional(bytes),
            .summary = std::move(summary),
            .instrument = std::move(instrument),
        };
    }
}
