#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "model/tick/AggressorSide.h"
#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/TradeTick.h"

// What the collector's tests share: instruments, items of them on one day, and the files written.
namespace scoof::collector::test {
    using namespace std::chrono_literals;

    inline const InstrumentId SOL = *InstrumentId::from("SOLUSDT-LINEAR.BYBIT");
    inline const InstrumentSpec SOL_SPEC = *InstrumentSpec::from(SOL, Price<>(1, 3), Quantity<>(1, 1), Quantity<>(1, 1)); // prices at 0.001, sizes at 0.1
    inline const InstrumentId BTC_SPOT = *InstrumentId::from("BTCUSDT-SPOT.BYBIT");
    inline const InstrumentSpec BTC_SPOT_SPEC = *InstrumentSpec::from(BTC_SPOT, Price<>(1, 3), Quantity<>(1, 1), Quantity<>(1, 1)); // as SOL, so that trade() fits it

    inline CryptoPerpetual sol_perpetual() {
        const auto sol = *Currency::from(8, "SOL");
        const auto usdt = *Currency::from(8, "USDT");
        return *CryptoPerpetual::from(SOL_SPEC, sol, usdt, usdt);
    }

    // SOL's spec as the instrument the collector is given, which its files name in their metadata.
    inline const Instrument SOL_PERPETUAL{sol_perpetual()};

    inline CurrencyPair btc_pair() {
        return *CurrencyPair::from(BTC_SPOT_SPEC, *Currency::from(8, "BTC"), *Currency::from(8, "USDT"));
    }

    // 2026-10-07 at `time` past midnight, UTC, in milliseconds since the epoch.
    inline std::chrono::milliseconds on_7th(const std::chrono::milliseconds time) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::sys_days{std::chrono::year(2026) / 10 / 7}.time_since_epoch()) + time;
    }

    inline TradeTick trade(const InstrumentId& instrument, const std::int64_t price, const std::string_view id, const std::chrono::milliseconds received) {
        return *TradeTick::from(instrument, Price<>(price, 3), Quantity<>(15, 1), AggressorSide::Buyer, id, received - 2ms, received);
    }

    // A directory to write to under the temporary one, not made yet: the collector makes it.
    inline std::filesystem::path temp_directory(const std::string_view stem) {
        return std::filesystem::temp_directory_path() / std::format("{}_{:08x}", stem, std::random_device{}());
    }

    // The names of the files in `directory`, in order.
    inline std::vector<std::string> file_names(const std::filesystem::path& directory) {
        std::vector<std::string> out;
        for (const auto& entry: std::filesystem::directory_iterator(directory)) {
            out.push_back(entry.path().filename().string());
        }
        std::ranges::sort(out);
        return out;
    }

    // Every item a reader of `path` gives, as `Reader::open(path, columns)` reads them.
    template<typename Reader, typename Columns>
    auto read_all(const std::filesystem::path& path, const Columns& columns) {
        auto reader = Reader::open(path, columns);
        EXPECT_TRUE(reader) << reader.error().detail;
        std::vector<std::remove_cvref_t<decltype(*reader->next())>> out;
        while (reader) {
            auto next = reader->next();
            if (!next) {
                EXPECT_FALSE(reader->error()) << reader->error()->detail;
                break;
            }
            out.push_back(std::move(*next));
        }
        return out;
    }
}
