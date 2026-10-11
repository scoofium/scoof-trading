#include "output/record/RecordWriter.h"

#include <array>
#include <utility>

#include "output/details/RecordFormat.h"
#include "output/sink/FileSink.h"

namespace scoof::output {
    std::expected<std::unique_ptr<RecordWriter>, std::error_code> RecordWriter::create(const std::filesystem::path& path, const AsyncWriterOptions options) {
        auto file = FileSink::open(path, FileMode::Truncate);
        if (!file) {
            return std::unexpected(file.error());
        }
        // Straight to the file, before the writer's thread starts: nothing can come before it.
        const auto header = details::record_format::header();
        (*file)->write(std::string_view(header.data(), header.size()));
        (*file)->flush();
        return std::unique_ptr<RecordWriter>(new RecordWriter(std::move(*file), options));
    }

    bool RecordWriter::write(const std::string_view payload) {
        // A payload over max_payload() makes a record over the ring's most, which the writer
        // refuses and counts; the length below is then never read.
        const auto length = details::record_format::little_endian(static_cast<std::uint32_t>(payload.size()));
        const std::array<std::string_view, 2> parts{std::string_view(length.data(), length.size()), payload};
        return _writer.write(parts);
    }

    std::size_t RecordWriter::max_payload() const noexcept {
        return _writer.max_record() - details::record_format::LENGTH_SIZE;
    }
}
