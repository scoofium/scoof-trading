#pragma once

// The files the inspector's tests look at, written as the collector writes its own: trades of an
// instrument, its instrument in their metadata or not, and files that are no Parquet.

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/TradeTick.h"
#include "store/writer/BarOptions.h"
#include "store/writer/InstrumentOptions.h"
#include "store/writer/ParquetWriter.h"
#include "store/writer/ParquetWriterOptions.h"

namespace scoof::inspector::test {
    // A perpetual of OKX's, of `tick` as its price increment, in hundredths.
    inline Instrument perpetual(const std::string_view id = "BTC-USDT-SWAP.OKX", const std::int64_t tick = 10) {
        const auto spec = InstrumentSpec::from(*InstrumentId::from(id), Price<>(tick, 2), Quantity<>(1, 2), Quantity<>(1, 2));
        return *CryptoPerpetual::from(*spec, *Currency::from(8, "BTC"), *Currency::from(6, "USDT"), *Currency::from(6, "USDT"), Quantity<>(1, 2));
    }

    // Trades of `instrument` at each of `times` written to `path`, its instrument in the file's
    // metadata as `options` say, the instrument's own by default.
    inline void write_trades(const std::filesystem::path& path, const Instrument& instrument, const std::initializer_list<std::chrono::milliseconds> times,
                             const std::optional<store::ParquetWriterOptions>& options = std::nullopt) {
        auto writer = store::ParquetWriter<TradeTick>::create(path, options.value_or(store::instrument_options<TradeTick>(instrument)));
        if (!writer) {
            throw std::runtime_error(writer.error().detail);
        }
        for (const auto at: times) {
            const auto trade = TradeTick::from(spec_of(instrument).id(), Price<>(6700010, 2), Quantity<>(5, 2), AggressorSide::Seller, "7", at, at + std::chrono::milliseconds(3));
            if (!trade || !writer->write(*trade)) {
                throw std::runtime_error("a trade could not be written");
            }
        }
        if (const auto closed = writer->close(); !closed) {
            throw std::runtime_error(closed.error().detail);
        }
    }

    // A day's file of `bar_type`'s bars of `instrument`, one bar closing at `closed`, as the
    // downloader writes it, the bar type in its metadata as `options` say, the downloader's own by
    // default.
    inline void write_bars(const std::filesystem::path& path, const Instrument& instrument, const BarType& bar_type, const std::chrono::milliseconds closed,
                           const std::optional<store::ParquetWriterOptions>& options = std::nullopt) {
        auto writer = store::ParquetWriter<Bar>::create(path, options.value_or(store::bar_options(instrument, bar_type)));
        if (!writer) {
            throw std::runtime_error(writer.error().detail);
        }
        const auto bar = Bar::from(bar_type, Price<>(670000, 1), Price<>(670100, 1), Price<>(669900, 1), Price<>(670050, 1), Quantity<>(5, 2), closed, closed + std::chrono::milliseconds(3));
        if (!bar || !writer->write(*bar)) {
            throw std::runtime_error("a bar could not be written");
        }
        if (const auto closed_file = writer->close(); !closed_file) {
            throw std::runtime_error(closed_file.error().detail);
        }
    }

    inline void write_text(const std::filesystem::path& path, const std::string_view text) {
        std::ofstream(path) << text;
    }

    // A directory of its own under the system's, removed when the test is done.
    class TempDirectory final {
    public:
        explicit TempDirectory(const std::string_view stem)
            : _path(std::filesystem::temp_directory_path() / std::format("{}_{}", stem, std::random_device{}())) {
            std::filesystem::create_directories(_path);
        }

        TempDirectory(const TempDirectory&) = delete;
        TempDirectory& operator=(const TempDirectory&) = delete;

        ~TempDirectory() {
            std::error_code error;
            static_cast<void>(std::filesystem::remove_all(_path, error)); // what is left is the system's to clear
        }

        [[nodiscard]]
        const std::filesystem::path& path() const noexcept {
            return _path;
        }

    private:
        std::filesystem::path _path;
    };
}
