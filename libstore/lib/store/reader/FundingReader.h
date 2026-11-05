#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>

#include "model/funding/FundingRate.h"
#include "store/StoreError.h"
#include "store/columns/FundingColumns.h"

namespace scoof::store {
    namespace details {
        class ParquetRows;
    }

    // Reads the funding rates of a Parquet file, a row at a time, as `columns` describes them,
    // in the order of the file's rows, which must be of ts_venue, never decreasing: the order a
    // backtest replays them in.
    class FundingReader final {
    public:
        [[nodiscard]]
        static std::expected<FundingReader, StoreError> open(const std::filesystem::path& path, const FundingColumns& columns);

        FundingReader(FundingReader&&) noexcept;
        FundingReader& operator=(FundingReader&&) noexcept;
        ~FundingReader();

        // The next rate; nothing once there is none, or once a row could not be read, when
        // error() says why. A reader that has failed stays so.
        [[nodiscard]]
        std::optional<FundingRate> next();

        [[nodiscard]]
        const std::optional<StoreError>& error() const noexcept {
            return _error;
        }

        // Rates read so far.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _count;
        }

    private:
        // Where each field's column is among those read.
        struct Positions final {
            std::size_t ts_venue = 0;
            std::size_t ts_local = 0;
            std::size_t instrument = 0;
            std::size_t rate = 0;
            std::size_t funding_time = 0;
            std::size_t mark_price = 0;
        };

        FundingReader(std::unique_ptr<details::ParquetRows> rows, const FundingColumns& columns, Positions at);

        std::unique_ptr<details::ParquetRows> _rows;
        Positions _at;
        FundingColumns _columns;
        std::optional<StoreError> _error;
        std::chrono::milliseconds _last_event{std::chrono::milliseconds::min()};
        std::uint64_t _count = 0;
    };
}
