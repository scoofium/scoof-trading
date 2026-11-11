#pragma once

#include <filesystem>
#include <vector>

#include "inspector/Finding.h"
#include "inspector/InspectedFile.h"

namespace scoof::inspector {
    // A directory's Parquet files, as a recording's or the downloader's are laid out, and what
    // of them does not hold together.
    struct DirectoryInspection final {
        std::filesystem::path directory;
        // In the order their periods begin, as their names say, then by name; files of names
        // of no period after, by name.
        std::vector<InspectedFile> files{};
        // Its .part files, by name: not read, as they have no footer yet.
        std::vector<std::filesystem::path> unfinished{};
        std::vector<Finding> findings{};
    };

    // The Parquet files directly in `directory`, each of its footer alone, and the findings of
    // them: each file that cannot be read, or whose instrument is refused; each .part; the
    // files of no instrument, together; each file of an instrument of another id than the
    // directory's name, where it is one; each file whose bar type is none, or of another
    // instrument than the file's, or not the bars its name says (BarHistoryLayout.h); and each
    // file, in their order, whose instrument is not listed as the one before it with an
    // instrument lists it, naming what changed.
    [[nodiscard]]
    DirectoryInspection inspect_directory(const std::filesystem::path& directory);

    // `root` and every directory under it that holds a Parquet file or a .part of one, in the
    // order of their paths, each of `root` written plainly (lexically_normal()).
    [[nodiscard]]
    std::vector<std::filesystem::path> parquet_directories(const std::filesystem::path& root);
}
