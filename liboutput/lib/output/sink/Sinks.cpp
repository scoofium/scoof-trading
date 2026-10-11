#include <cstdio>

#include "output/details/File.h"
#include "output/sink/FileSink.h"
#include "output/sink/StdoutSink.h"

namespace scoof::output {
    std::expected<std::unique_ptr<FileSink>, std::error_code> FileSink::open(const std::filesystem::path& path, const FileMode mode) {
        const auto file = details::open_file(path, mode == FileMode::Append ? "ab" : "wb");
        if (!file) {
            return std::unexpected(file.error());
        }
        // Batches are written whole; a larger buffer only saves system calls for small ones.
        std::setvbuf(*file, nullptr, _IOFBF, 1 << 16);
        return std::unique_ptr<FileSink>(new FileSink(*file));
    }

    FileSink::~FileSink() {
        std::fclose(_file);
    }

    void FileSink::write(const std::string_view batch) {
        std::fwrite(batch.data(), 1, batch.size(), _file);
    }

    void FileSink::flush() {
        std::fflush(_file);
    }

    void StdoutSink::write(const std::string_view batch) {
        std::fwrite(batch.data(), 1, batch.size(), stdout);
        std::fflush(stdout);
    }

    void StdoutSink::flush() {
        std::fflush(stdout);
    }
}
