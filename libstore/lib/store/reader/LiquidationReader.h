#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "model/liquidation/Liquidation.h"
#include "store/StoreError.h"
#include "store/columns/LiquidationColumns.h"

namespace scoof::store {
    namespace details {
        class ParquetRows;
    }

    // Reads the liquidations of a Parquet file, as `columns` describes them, in the order of
    // their ts_venue, never decreasing: the order a backtest replays them in. Unlike the other
    // readers', the file's rows need not be in that order, as venues push liquidations out of
    // it (OKX's by up to a second), and a recording keeps them as they came: the file is read
    // whole on the first next(), which a file of liquidations, a few rows an hour, allows.
    class LiquidationReader final {
    public:
        [[nodiscard]]
        static std::expected<LiquidationReader, StoreError> open(const std::filesystem::path& path, const LiquidationColumns& columns);

        LiquidationReader(LiquidationReader&&) noexcept;
        LiquidationReader& operator=(LiquidationReader&&) noexcept;
        ~LiquidationReader();

        // The next liquidation; nothing once there is none, or once the file could not be read,
        // when error() says why: a row of a side neither "long" nor "short", or of a size of
        // zero, among others, which fails the whole file before any of it is given. A reader
        // that has failed stays so.
        [[nodiscard]]
        std::optional<Liquidation> next();

        [[nodiscard]]
        const std::optional<StoreError>& error() const noexcept {
            return _error;
        }

        // Liquidations given so far.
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
            std::size_t side = 0;
            std::size_t price = 0;
            std::size_t size = 0;
        };

        LiquidationReader(std::unique_ptr<details::ParquetRows> rows, const LiquidationColumns& columns, Positions at);

        // The next row of the file, in its order; nothing at its end, or on an error, kept.
        [[nodiscard]]
        std::optional<Liquidation> read_row();
        // Reads every row into `_sorted`, in the order of ts_venue, rows of one time as the file has them.
        void read_all();

        std::unique_ptr<details::ParquetRows> _rows;
        Positions _at;
        LiquidationColumns _columns;
        std::optional<StoreError> _error;
        std::vector<Liquidation> _sorted; // the file's rows, once read, given from the front
        std::size_t _next = 0;            // in `_sorted`
        bool _read = false;
        std::uint64_t _count = 0;
    };
}
