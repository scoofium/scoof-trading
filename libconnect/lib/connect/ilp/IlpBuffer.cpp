#include "connect/ilp/IlpBuffer.h"

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <utility>

namespace scoof::ilp {
    namespace {
        // The binary values' first byte, after the '=' that says it is binary.
        constexpr char ARRAY_TYPE = 14;
        constexpr char DOUBLE_TYPE = 16;
        constexpr char DECIMAL_TYPE = 23;
        // An array's element type.
        constexpr char DOUBLE_ELEMENT = 10;

        // The largest array QuestDB takes, in bytes of its values.
        constexpr std::size_t MAX_ARRAY_BYTES = std::size_t{512} * 1024 * 1024;

        [[nodiscard]]
        bool is_utf8(const std::string_view text) noexcept {
            const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
            const std::size_t size = text.size();
            for (std::size_t i = 0; i < size;) {
                const unsigned char lead = bytes[i];
                if (lead < 0x80) {
                    ++i;
                    continue;
                }
                std::size_t length = 0;
                std::uint32_t point = 0;
                std::uint32_t least = 0;
                if ((lead & 0xE0) == 0xC0) {
                    length = 2;
                    point = lead & 0x1F;
                    least = 0x80;
                } else if ((lead & 0xF0) == 0xE0) {
                    length = 3;
                    point = lead & 0x0F;
                    least = 0x800;
                } else if ((lead & 0xF8) == 0xF0) {
                    length = 4;
                    point = lead & 0x07;
                    least = 0x10000;
                } else {
                    return false;
                }
                if (size - i < length) {
                    return false;
                }
                for (std::size_t k = 1; k < length; ++k) {
                    if ((bytes[i + k] & 0xC0) != 0x80) {
                        return false;
                    }
                    point = (point << 6) | (bytes[i + k] & 0x3F);
                }
                // Overlong forms, surrogates and what is past Unicode are not UTF-8.
                if (point < least || (point >= 0xD800 && point <= 0xDFFF) || point > 0x10FFFF) {
                    return false;
                }
                i += length;
            }
            return true;
        }

        // The characters QuestDB takes in no name: the control characters below 0x10, DEL, and
        // the byte order mark.
        [[nodiscard]]
        bool has_forbidden_control(const std::string_view name) noexcept {
            for (const char c: name) {
                const auto byte = static_cast<unsigned char>(c);
                if (byte < 0x10 || byte == 0x7F) {
                    return true;
                }
            }
            return name.find("\xEF\xBB\xBF") != std::string_view::npos;
        }

        [[nodiscard]]
        bool valid_table_name(const std::string_view name) noexcept {
            if (name.empty() || name.front() == '.' || name.back() == '.' || name.find("..") != std::string_view::npos) {
                return false;
            }
            return name.find_first_of("?,'\"\\/:()+*%~") == std::string_view::npos && !has_forbidden_control(name);
        }

        [[nodiscard]]
        bool valid_column_name(const std::string_view name) noexcept {
            return !name.empty() && name.find_first_of("?.,'\"\\/:()+-*%~") == std::string_view::npos && !has_forbidden_control(name);
        }

        // What ILP reads unquoted, names and symbols: a backslash before each character that
        // would end it.
        void write_unquoted(std::string& out, const std::string_view text) {
            for (const char c: text) {
                if (c == ' ' || c == ',' || c == '=' || c == '\n' || c == '\r' || c == '\\') {
                    out.push_back('\\');
                }
                out.push_back(c);
            }
        }

        void write_quoted(std::string& out, const std::string_view text) {
            out.push_back('"');
            for (const char c: text) {
                if (c == '"' || c == '\\' || c == '\n' || c == '\r') {
                    out.push_back('\\');
                }
                out.push_back(c);
            }
            out.push_back('"');
        }

        template<typename T>
        void write_decimal_digits(std::string& out, const T value) {
            std::array<char, 24> digits{};
            const auto [end, ec] = std::to_chars(digits.data(), digits.data() + digits.size(), value);
            static_cast<void>(ec); // 24 characters hold any 64-bit integer
            out.append(digits.data(), end);
        }

        // Little-endian, whatever the machine's order, as ILP's binary values are.
        void write_le32(std::string& out, const std::uint32_t value) {
            for (int i = 0; i < 4; ++i) {
                out.push_back(static_cast<char>(value >> (8 * i)));
            }
        }

        void write_le64(std::string& out, const std::uint64_t value) {
            for (int i = 0; i < 8; ++i) {
                out.push_back(static_cast<char>(value >> (8 * i)));
            }
        }
    }

    IlpBuffer::IlpBuffer(const IlpVersion version, const std::size_t max_name_length):
        _version(version),
        _max_name_length(max_name_length) {}

    void IlpBuffer::refuse(const errc error, const std::string_view name) {
        if (!_refused) {
            _refused = IlpError{.error = error, .name = std::string(name)};
        }
    }

    IlpBuffer& IlpBuffer::table(const std::string_view name) {
        if (_stage != Stage::idle) {
            // The line before was never ended: it goes, and this one is refused, so that at()
            // says so rather than a line being lost unseen.
            _bytes.resize(_line_start);
            _refused.reset();
            refuse(errc::line_unfinished, name);
        }
        _stage = Stage::symbols;
        _line_columns = 0;
        if (_refused) {
            return *this;
        }
        if (name.size() > _max_name_length) {
            refuse(errc::name_too_long, name);
        } else if (!is_utf8(name)) {
            refuse(errc::invalid_utf8, name);
        } else if (!valid_table_name(name)) {
            refuse(errc::invalid_table_name, name);
        } else {
            write_unquoted(_bytes, name);
        }
        return *this;
    }

    bool IlpBuffer::begin_column(const std::string_view name, const IlpVersion needs) {
        if (_stage == Stage::idle) {
            // No line to refuse: at() is told, as a line of its own.
            _stage = Stage::symbols;
            refuse(errc::no_line, name);
        }
        if (_refused) {
            return false;
        }
        if (name.size() > _max_name_length) {
            refuse(errc::name_too_long, name);
        } else if (!is_utf8(name)) {
            refuse(errc::invalid_utf8, name);
        } else if (!valid_column_name(name)) {
            refuse(errc::invalid_column_name, name);
        } else if (std::to_underlying(_version) < std::to_underlying(needs)) {
            refuse(errc::needs_newer_version, name);
        }
        if (_refused) {
            return false;
        }

        _bytes.push_back(_stage == Stage::symbols ? ' ' : ',');
        _stage = Stage::columns;
        ++_line_columns;
        write_unquoted(_bytes, name);
        _bytes.push_back('=');
        return true;
    }

    IlpBuffer& IlpBuffer::symbol(const std::string_view name, const std::string_view value) {
        if (_stage == Stage::idle) {
            _stage = Stage::symbols;
            refuse(errc::no_line, name);
        }
        if (_refused) {
            return *this;
        }
        if (_stage == Stage::columns) {
            refuse(errc::symbol_after_column, name);
        } else if (name.size() > _max_name_length) {
            refuse(errc::name_too_long, name);
        } else if (!is_utf8(name) || !is_utf8(value)) {
            refuse(errc::invalid_utf8, name);
        } else if (!valid_column_name(name)) {
            refuse(errc::invalid_column_name, name);
        } else {
            _bytes.push_back(',');
            write_unquoted(_bytes, name);
            _bytes.push_back('=');
            write_unquoted(_bytes, value);
            ++_line_columns;
        }
        return *this;
    }

    IlpBuffer& IlpBuffer::int64(const std::string_view name, const std::int64_t value) {
        if (begin_column(name)) {
            write_decimal_digits(_bytes, value);
            _bytes.push_back('i');
        }
        return *this;
    }

    void IlpBuffer::write_binary_double(const double value) {
        write_le64(_bytes, std::bit_cast<std::uint64_t>(value));
    }

    IlpBuffer& IlpBuffer::float64(const std::string_view name, const double value) {
        if (!begin_column(name)) {
            return *this;
        }
        if (std::to_underlying(_version) >= std::to_underlying(IlpVersion::v2)) {
            _bytes.push_back('=');
            _bytes.push_back(DOUBLE_TYPE);
            write_binary_double(value);
            return *this;
        }
        if (std::isnan(value)) {
            _bytes.append("NaN");
        } else if (std::isinf(value)) {
            _bytes.append(value > 0 ? "Infinity" : "-Infinity");
        } else {
            std::array<char, 32> digits{};
            const auto [end, ec] = std::to_chars(digits.data(), digits.data() + digits.size(), value);
            static_cast<void>(ec); // 32 characters hold the shortest form of any double
            _bytes.append(digits.data(), end);
        }
        return *this;
    }

    IlpBuffer& IlpBuffer::boolean(const std::string_view name, const bool value) {
        if (begin_column(name)) {
            _bytes.push_back(value ? 't' : 'f');
        }
        return *this;
    }

    IlpBuffer& IlpBuffer::string(const std::string_view name, const std::string_view value) {
        if (!is_utf8(value)) {
            if (_stage == Stage::idle) {
                _stage = Stage::symbols;
                refuse(errc::no_line, name);
            }
            refuse(errc::invalid_utf8, name);
            return *this;
        }
        if (begin_column(name)) {
            write_quoted(_bytes, value);
        }
        return *this;
    }

    IlpBuffer& IlpBuffer::timestamp(const std::string_view name, const IlpTimestamp value) {
        const auto nanos = value.time_since_epoch().count();
        if (nanos < 0) {
            if (_stage == Stage::idle) {
                _stage = Stage::symbols;
                refuse(errc::no_line, name);
            }
            refuse(errc::negative_timestamp, name);
            return *this;
        }
        if (!begin_column(name)) {
            return *this;
        }
        if (std::to_underlying(_version) >= std::to_underlying(IlpVersion::v2)) {
            write_decimal_digits(_bytes, nanos);
            _bytes.push_back('n');
        } else {
            write_decimal_digits(_bytes, nanos / 1000);
            _bytes.push_back('t');
        }
        return *this;
    }

    IlpBuffer& IlpBuffer::decimal(const std::string_view name, const IlpDecimal value) {
        if (!begin_column(name, IlpVersion::v3)) {
            return *this;
        }
        if (value.scale() > MAX_DECIMAL_SCALE) {
            refuse(errc::invalid_decimal, name);
            return *this;
        }
        const auto bytes = value.bytes();
        _bytes.push_back('=');
        _bytes.push_back(DECIMAL_TYPE);
        _bytes.push_back(static_cast<char>(value.scale()));
        _bytes.push_back(static_cast<char>(bytes.size()));
        _bytes.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return *this;
    }

    IlpBuffer& IlpBuffer::float64_array(const std::string_view name, const std::span<const std::size_t> shape, const std::span<const double> values) {
        if (!begin_column(name, IlpVersion::v2)) {
            return *this;
        }
        if (shape.empty() || shape.size() > MAX_ARRAY_DIMENSIONS) {
            refuse(errc::invalid_array, name);
            return *this;
        }
        std::size_t count = 1;
        for (const auto length: shape) {
            if (length > MAX_ARRAY_DIMENSION_LENGTH || (length != 0 && count > MAX_ARRAY_BYTES / sizeof(double) / length)) {
                refuse(errc::invalid_array, name);
                return *this;
            }
            count *= length;
        }
        if (count != values.size()) {
            refuse(errc::invalid_array, name);
            return *this;
        }

        _bytes.push_back('=');
        _bytes.push_back(ARRAY_TYPE);
        _bytes.push_back(DOUBLE_ELEMENT);
        _bytes.push_back(static_cast<char>(shape.size()));
        for (const auto length: shape) {
            write_le32(_bytes, static_cast<std::uint32_t>(length));
        }
        _bytes.reserve(_bytes.size() + values.size() * sizeof(double));
        for (const double value: values) {
            write_binary_double(value);
        }
        return *this;
    }

    IlpBuffer& IlpBuffer::float64_array(const std::string_view name, const std::span<const double> values) {
        const std::array<std::size_t, 1> shape{values.size()};
        return float64_array(name, shape, values);
    }

    std::expected<void, IlpError> IlpBuffer::at(const IlpTimestamp time) {
        return end_line(time);
    }

    std::expected<void, IlpError> IlpBuffer::at_now() {
        return end_line(std::nullopt);
    }

    std::expected<void, IlpError> IlpBuffer::end_line(const std::optional<IlpTimestamp> time) {
        if (_stage == Stage::idle) {
            return std::unexpected(IlpError{.error = errc::no_line});
        }
        if (!_refused && time && time->time_since_epoch().count() < 0) {
            refuse(errc::negative_timestamp);
        }
        if (!_refused && _line_columns == 0) {
            refuse(errc::empty_line);
        }

        _stage = Stage::idle;
        if (_refused) {
            _bytes.resize(_line_start);
            auto refused = std::move(*_refused);
            _refused.reset();
            return std::unexpected(std::move(refused));
        }

        if (time) {
            _bytes.push_back(' ');
            write_decimal_digits(_bytes, time->time_since_epoch().count());
            if (std::to_underlying(_version) >= std::to_underlying(IlpVersion::v2)) {
                _bytes.push_back('n');
            }
        }
        _bytes.push_back('\n');
        _line_start = _bytes.size();
        ++_rows;
        return {};
    }

    std::string_view IlpBuffer::data() const noexcept {
        return std::string_view(_bytes).substr(0, _line_start);
    }

    std::size_t IlpBuffer::size() const noexcept {
        return _line_start;
    }

    std::size_t IlpBuffer::rows() const noexcept {
        return _rows;
    }

    bool IlpBuffer::empty() const noexcept {
        return _rows == 0;
    }

    IlpVersion IlpBuffer::version() const noexcept {
        return _version;
    }

    std::string IlpBuffer::release() {
        std::string begun = _bytes.substr(_line_start);
        _bytes.resize(_line_start);
        std::string lines = std::move(_bytes);
        _bytes = std::move(begun);
        _line_start = 0;
        _rows = 0;
        return lines;
    }

    void IlpBuffer::discard_line() noexcept {
        _bytes.resize(_line_start);
        _stage = Stage::idle;
        _line_columns = 0;
        _refused.reset();
    }

    void IlpBuffer::clear() noexcept {
        _bytes.clear();
        _line_start = 0;
        _rows = 0;
        _stage = Stage::idle;
        _line_columns = 0;
        _refused.reset();
    }

    void IlpBuffer::reserve(const std::size_t bytes) {
        _bytes.reserve(bytes);
    }
}
