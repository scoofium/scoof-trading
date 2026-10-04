#include <cerrno>
#include <cstdio>

#include "output/FileSink.h"
#include "output/StdoutSink.h"

namespace scoof::output {
    std::expected<std::unique_ptr<FileSink>, std::error_code> FileSink::open(const std::filesystem::path& path, const FileMode mode) {
        std::FILE* file = std::fopen(path.string().c_str(), mode == FileMode::Append ? "ab" : "wb");
        if (file == nullptr) {
            return std::unexpected(std::error_code(errno, std::generic_category()));
        }
        // Batches are written whole; a larger buffer only saves system calls for small ones.
        std::setvbuf(file, nullptr, _IOFBF, 1 << 16);
        return std::unique_ptr<FileSink>(new FileSink(file));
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
