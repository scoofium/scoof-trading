#pragma once

#include <cstdio>
#include <expected>
#include <filesystem>
#include <memory>
#include <string_view>
#include <system_error>

#include "output/sink/FileMode.h"
#include "output/sink/Sink.h"

namespace scoof::output {
    // Writes to a file, through the C library's buffer: flush() hands it to the OS, which
    // writes it to disk in its own time; nothing here waits for the disk (no fsync).
    class FileSink final: public Sink {
    public:
        // Opens `path`, creating it if need be.
        [[nodiscard]]
        static std::expected<std::unique_ptr<FileSink>, std::error_code> open(const std::filesystem::path& path, FileMode mode = FileMode::Append);

        ~FileSink() override;

        FileSink(const FileSink&) = delete;
        FileSink& operator=(const FileSink&) = delete;

        void write(std::string_view batch) override;
        void flush() override;

    private:
        explicit FileSink(std::FILE* file) noexcept:
            _file(file) {}

        std::FILE* _file;
    };
}
