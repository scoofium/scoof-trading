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
#include <utility>
#include <vector>

#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/TradeTick.h"
#include "store/reader/BookReader.h"
#include "store/reader/TradeReader.h"

// What the tests of the writers of recordings share: an instrument, items of it on one day,
// and the files they write, read back.
namespace scoof::store::test {
    using namespace std::chrono_literals;

    inline const InstrumentId SOL = *InstrumentId::from("SOLUSDT-LINEAR.BYBIT");
    inline const InstrumentSpec SPEC = *InstrumentSpec::from(SOL, Price<>(1, 3), Quantity<>(1, 1), Quantity<>(1, 1)); // prices at 0.001, sizes at 0.1

    // 2026-10-07 at `time` past midnight, UTC, in milliseconds since the epoch.
    inline std::chrono::milliseconds on_7th(const std::chrono::milliseconds time) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::sys_days{std::chrono::year(2026) / 10 / 7}.time_since_epoch()) + time;
    }

    inline TradeTick trade(const std::int64_t price, const std::string_view id, const std::chrono::milliseconds received) {
        return *TradeTick::from(SOL, Price<>(price, 3), Quantity<>(15, 1), AggressorSide::Buyer, id, received - 2ms, received);
    }

    inline OrderBookDeltas book(std::vector<OrderBookDelta> deltas, const bool snapshot, const std::uint64_t sequence, const std::chrono::milliseconds received) {
        return *OrderBookDeltas::from(SOL, 3, 1, std::move(deltas), snapshot, sequence, received - 2ms, received);
    }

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

    inline std::vector<TradeTick> read_trades(const std::filesystem::path& path) {
        store::TradeColumns columns;
        columns.price_precision = 3;
        columns.size_precision = 1;
        return read_all<store::TradeReader>(path, columns);
    }

    inline std::vector<OrderBookDeltas> read_books(const std::filesystem::path& path) {
        store::BookColumns columns;
        columns.price_precision = 3;
        columns.size_precision = 1;
        return read_all<store::BookReader>(path, columns);
    }

    // A directory to write to under the temporary one, not made yet: the writers make it. Its
    // parent is the test's own, to remove.
    inline std::filesystem::path temp_directory(const std::string_view stem) {
        return std::filesystem::temp_directory_path() / std::format("{}_{:08x}", stem, std::random_device{}()) / "SOLUSDT";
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
}
