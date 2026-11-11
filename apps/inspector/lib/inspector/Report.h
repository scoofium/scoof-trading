#pragma once

#include <string>

#include "inspector/DirectoryInspection.h"
#include "inspector/InspectedFile.h"
#include "inspector/ReportDetail.h"

namespace scoof::inspector {
    // A file in full, as lines, each ended: its rows and size, what wrote it, the instrument
    // its metadata holds, key by key, and whether the model takes it, its columns with their
    // types and the times they span, and its other metadata; or why it cannot be read.
    [[nodiscard]]
    std::string file_report(const InspectedFile& file, const ReportDetail& detail);

    // A directory, as lines, each ended: what it holds, its files a line each, with their rows,
    // size and the times of their rows, and what of them does not hold together.
    [[nodiscard]]
    std::string directory_report(const DirectoryInspection& inspection);
}
