#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "store/StoreError.h"
#include "store/columns/BarColumns.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    namespace details {
        class ParquetRows;
    }

    // Reads the bars of a Parquet file, a row at a time, as `columns` describes them, in the
    // order of the file's rows, which must be of ts_venue, never decreasing: when each bar
    // closed. Every bar is of `bar_type`, which the bars refer to rather than hold a copy of, so
    // it is the caller's, and must outlive the reader and every bar it gives; a row of another
    // stops the reader. ChainedReader reads days of them as one when given it as a
    // std::reference_wrapper: ChainedReader<BarReader, BarColumns, std::reference_wrapper<const BarType>>.
    class BarReader final {
    public:
        // Fails as ParquetRows fails to open the file, when its metadata says it is of bars of
        // another type than `bar_type` (BarTypeMetadata.h), or when a precision is not given
        // and a column of prices or of the volume is not of decimals, of a scale a Fixed can hold.
        [[nodiscard]]
        static std::expected<BarReader, StoreError> open(const std::filesystem::path& path, const BarColumns& columns, const BarType& bar_type);

        BarReader(BarReader&&) noexcept;
        BarReader& operator=(BarReader&&) noexcept;
        ~BarReader();

        // The next bar; nothing once there is none, or once a row could not be read, when
        // error() says why. A reader that has failed stays so.
        [[nodiscard]]
        std::optional<Bar> next();

        [[nodiscard]]
        const std::optional<StoreError>& error() const noexcept {
            return _error;
        }

        // Bars read so far.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _count;
        }

        // The precisions the bars are read at: those given, else those of the file.
        [[nodiscard]]
        FixedPrecision price_precision() const noexcept {
            return _price_precision;
        }

        [[nodiscard]]
        FixedPrecision size_precision() const noexcept {
            return _size_precision;
        }

    private:
        // Where each field's column is among those read.
        struct Positions final {
            std::size_t ts_venue = 0;
            std::size_t ts_local = 0;
            std::size_t bar_type = 0;
            std::size_t open = 0;
            std::size_t high = 0;
            std::size_t low = 0;
            std::size_t close = 0;
            std::size_t volume = 0;
        };

        BarReader(std::unique_ptr<details::ParquetRows> rows, const BarColumns& columns, const BarType& bar_type, Positions at, FixedPrecision price_precision,
                  FixedPrecision size_precision);

        std::unique_ptr<details::ParquetRows> _rows;
        const BarType* _bar_type; // the caller's, never null
        std::string _bar_type_text; // as ParquetWriter writes it: a type has no other written form
        Positions _at;
        BarColumns _columns;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        std::optional<StoreError> _error;
        std::chrono::milliseconds _last_event{std::chrono::milliseconds::min()};
        std::uint64_t _count = 0;
    };
}
