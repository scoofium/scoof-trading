#include "output/record/RecordReader.h"

#include <array>
#include <cstring>

#include "output/details/File.h"
#include "output/details/RecordFormat.h"

namespace scoof::output {
    std::expected<RecordReader, RecordReadError> RecordReader::open(const std::filesystem::path& path) {
        const auto opened = details::open_file(path, "rb");
        if (!opened) {
            return std::unexpected(RecordReadError{.errc = RecordReadErrc::open_failed, .cause = opened.error()});
        }
        std::FILE* file = *opened;
        RecordReader reader(file);
        // Replays are read straight through: a large buffer saves system calls.
        std::setvbuf(file, nullptr, _IOFBF, 1 << 20);

        std::array<unsigned char, details::record_format::HEADER_SIZE> header{};
        if (std::fread(header.data(), 1, header.size(), file) != header.size()
            || std::memcmp(header.data(), details::record_format::MAGIC.data(), details::record_format::MAGIC.size()) != 0) {
            return std::unexpected(RecordReadError{.errc = RecordReadErrc::not_a_record_file});
        }
        if (details::record_format::from_little_endian(header.data() + 8) != details::record_format::VERSION) {
            return std::unexpected(RecordReadError{.errc = RecordReadErrc::unsupported_version});
        }
        return reader;
    }

    std::optional<std::string_view> RecordReader::next() {
        if (_status != RecordReadStatus::Reading) {
            return std::nullopt;
        }
        std::array<unsigned char, details::record_format::LENGTH_SIZE> length_bytes{};
        const std::size_t got = std::fread(length_bytes.data(), 1, length_bytes.size(), _file.get());
        if (got == 0 && std::feof(_file.get())) {
            _status = RecordReadStatus::Ended;
            return std::nullopt;
        }
        if (got != length_bytes.size()) {
            _status = RecordReadStatus::Truncated;
            return std::nullopt;
        }
        const std::uint32_t length = details::record_format::from_little_endian(length_bytes.data());
        if (length > MAX_PAYLOAD) {
            _status = RecordReadStatus::Corrupt;
            return std::nullopt;
        }
        _payload.resize(length);
        if (std::fread(_payload.data(), 1, length, _file.get()) != length) {
            _status = RecordReadStatus::Truncated;
            return std::nullopt;
        }
        ++_count;
        return std::string_view(_payload);
    }
}
