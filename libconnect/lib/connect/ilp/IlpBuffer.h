#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "connect/ilp/IlpDecimal.h"
#include "connect/ilp/IlpTimestamp.h"
#include "connect/ilp/IlpVersion.h"
#include "connect/ilp/error/IlpError.h"

namespace scoof::ilp {
    // Lines of InfluxDB Line Protocol, as QuestDB reads them, written one after the other:
    // bytes alone, sent by an IlpClient or anything else.
    //
    //     buffer.table("trades").symbol("instrument", "BTCUSDT").decimal("price", price).at(ts)
    //
    // A line is a table, its symbols, then its other columns, then its time, at() ending it.
    // Whatever a line is refused for is kept until at(), which returns it: the calls before it
    // then do nothing, and the line is taken out, so that the buffer only ever holds whole
    // lines that QuestDB can read. What a column cannot be is refused here rather than by the
    // server, which would refuse the whole batch.
    //
    // A buffer writes one protocol version, which the server must take: doubles in binary and
    // arrays need v2, decimals v3.
    //
    // Of one thread at a time; a buffer is handed on whole, as to IlpClient::send().
    class IlpBuffer final {
    public:
        // QuestDB's longest name of a table or column, by default (cairo.max.file.name.length).
        static constexpr std::size_t DEFAULT_MAX_NAME_LENGTH = 127;
        // The most dimensions an array has, and the longest one, as QuestDB takes them.
        static constexpr std::size_t MAX_ARRAY_DIMENSIONS = 32;
        static constexpr std::size_t MAX_ARRAY_DIMENSION_LENGTH = (std::size_t{1} << 28) - 1;
        // A decimal's largest scale.
        static constexpr std::uint8_t MAX_DECIMAL_SCALE = 76;

        explicit IlpBuffer(IlpVersion version = IlpVersion::v3, std::size_t max_name_length = DEFAULT_MAX_NAME_LENGTH);

        // Begins a line of `name`'s table.
        IlpBuffer& table(std::string_view name);

        // A symbol, which comes before the line's other columns: a value of few distinct ones,
        // such as an instrument or a side, which QuestDB keeps once and refers to.
        IlpBuffer& symbol(std::string_view name, std::string_view value);

        // The line's other columns, of the types they are written as.
        IlpBuffer& int64(std::string_view name, std::int64_t value);
        // In binary from v2, exact; as text before, the shortest that reads back the same.
        IlpBuffer& float64(std::string_view name, double value);
        IlpBuffer& boolean(std::string_view name, bool value);
        IlpBuffer& string(std::string_view name, std::string_view value);
        // In nanoseconds from v2; in microseconds before, finer ones dropped.
        IlpBuffer& timestamp(std::string_view name, IlpTimestamp value);
        // From v3.
        IlpBuffer& decimal(std::string_view name, IlpDecimal value);
        // An array of doubles from v2, of `shape`'s dimensions, `values` in row-major order: a
        // book's side is a 2 by n of its prices and sizes, for one.
        IlpBuffer& float64_array(std::string_view name, std::span<const std::size_t> shape, std::span<const double> values);
        // One dimension: the values as they are.
        IlpBuffer& float64_array(std::string_view name, std::span<const double> values);

        // Ends the line at `time`, its designated timestamp, or takes it out and says why.
        [[nodiscard]]
        std::expected<void, IlpError> at(IlpTimestamp time);
        // Ends the line at the time the server takes it.
        [[nodiscard]]
        std::expected<void, IlpError> at_now();

        // The whole lines written, each ending with a newline: not one begun and not ended yet.
        [[nodiscard]]
        std::string_view data() const noexcept;

        // Their bytes and their number.
        [[nodiscard]]
        std::size_t size() const noexcept;
        [[nodiscard]]
        std::size_t rows() const noexcept;
        [[nodiscard]]
        bool empty() const noexcept;

        [[nodiscard]]
        IlpVersion version() const noexcept;

        // Takes the whole lines out, leaving the buffer empty but for a line begun, which stays.
        [[nodiscard]]
        std::string release();

        // Takes out the line begun, if any, and whatever it was refused for, leaving the whole
        // lines before: for a writer that finds, midway, that it cannot write the line.
        void discard_line() noexcept;

        // Takes everything out, a line begun too.
        void clear() noexcept;

        void reserve(std::size_t bytes);

    private:
        enum class Stage: std::uint8_t {
            idle,    // between lines
            symbols, // after table() or a symbol
            columns, // after a column that is not a symbol
        };

        // Whether a column of `name` may be written now: none refused yet, a line begun, the
        // name valid, and `needs` the buffer's version at least. Writes its separator and name.
        [[nodiscard]]
        bool begin_column(std::string_view name, IlpVersion needs = IlpVersion::v1);

        // With no line begun, begins one refused (errc::no_line), so that at() tells of what was
        // written outside a line, as of a line of its own.
        void begin_line_if_idle(std::string_view name);

        // Whether `name` may be a table's or a column's, as `valid` says of its characters: not
        // too long, UTF-8, and valid; refusing the line, with `invalid` for its characters, if not.
        [[nodiscard]]
        bool check_name(std::string_view name, bool (*valid)(std::string_view) noexcept, errc invalid);

        void refuse(errc error, std::string_view name = {});

        [[nodiscard]]
        std::expected<void, IlpError> end_line(std::optional<IlpTimestamp> time);

        void write_binary_double(double value);

        std::string _bytes;
        std::size_t _line_start{0}; // where the line begun starts: all before it is whole lines
        std::size_t _rows{0};
        std::size_t _line_columns{0}; // symbols and columns of the line begun
        IlpVersion _version;
        std::size_t _max_name_length;
        Stage _stage{Stage::idle};
        std::optional<IlpError> _refused{}; // of the line begun
    };
}
