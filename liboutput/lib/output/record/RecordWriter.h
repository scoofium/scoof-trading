#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <string_view>
#include <system_error>

#include "output/writer/AsyncWriter.h"
#include "output/writer/AsyncWriterOptions.h"

namespace scoof::output {
    // Dumps records, any bytes at all, to a record file (see output/details/RecordFormat.h) through an
    // AsyncWriter: write() frames a payload and copies it into the calling thread's ring, and
    // returns; the writer's thread does the file I/O. Read the file back with RecordReader.
    //
    // As for AsyncWriter: any thread may write, records of one thread keep their order, a full
    // ring drops a record and counts it, and destroying the writer writes everything.
    class RecordWriter final {
    public:
        // Creates the file at `path`, emptying one already there, and writes its header.
        [[nodiscard]]
        static std::expected<std::unique_ptr<RecordWriter>, std::error_code> create(const std::filesystem::path& path, AsyncWriterOptions options = {});

        RecordWriter(const RecordWriter&) = delete;
        RecordWriter& operator=(const RecordWriter&) = delete;

        // Any thread. Copies `payload` to be written as one record; false, counting it as
        // dropped, when the thread's ring has no room, or it is longer than max_payload().
        bool write(std::string_view payload);

        // As AsyncWriter's.
        void prepare() {
            _writer.prepare();
        }

        void flush() {
            _writer.flush();
        }

        [[nodiscard]]
        std::size_t max_payload() const noexcept;

        [[nodiscard]]
        std::uint64_t dropped() const noexcept {
            return _writer.dropped();
        }

        [[nodiscard]]
        std::uint64_t written() const noexcept {
            return _writer.written();
        }

    private:
        RecordWriter(std::unique_ptr<Sink> sink, AsyncWriterOptions options):
            _writer(std::move(sink), options) {}

        AsyncWriter _writer;
    };
}
