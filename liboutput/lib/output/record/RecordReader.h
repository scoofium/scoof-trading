#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "output/record/RecordReadError.h"
#include "output/record/RecordReadStatus.h"

namespace scoof::output {
    // Reads a record file written by RecordWriter, one record at a time, from a buffered stream:
    // files of any size, as replays may be.
    class RecordReader final {
    public:
        // The longest payload read; a longer length means the file is corrupt.
        static constexpr std::size_t MAX_PAYLOAD = std::size_t{1} << 30;

        [[nodiscard]]
        static std::expected<RecordReader, RecordReadError> open(const std::filesystem::path& path);

        // The next record's payload, valid until the next call; nothing once there is none,
        // when status() says why.
        [[nodiscard]]
        std::optional<std::string_view> next();

        [[nodiscard]]
        RecordReadStatus status() const noexcept {
            return _status;
        }

        // Records read so far.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _count;
        }

    private:
        struct Close final {
            void operator()(std::FILE* file) const noexcept {
                std::fclose(file);
            }
        };

        explicit RecordReader(std::FILE* file):
            _file(file) {}

        std::unique_ptr<std::FILE, Close> _file;
        std::string _payload;
        RecordReadStatus _status = RecordReadStatus::Reading;
        std::uint64_t _count = 0;
    };
}
