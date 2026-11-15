#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

#include "adapter/common/feed/FeedData.h"
#include "collector/CollectorError.h"
#include "collector/DataSeen.h"
#include "collector/MarketCollectorConfig.h"
#include "collector/MarketCollectorStats.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/Instrument.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "store/StoreError.h"
#include "store/recording/RecordedData.h"
#include "store/writer/AsyncRecorder.h"
#include "tools/str/CStringMap.h"

namespace scoof::collector {
    // Records a market feed's data to Parquet files, as libstore's AsyncRecorder writes them:
    // from a thread of its own, so that the feed's loop never waits for a file, a file each
    // period of the items' ts_local, and each file of books begun with a snapshot of the book,
    // so that every file replays alone. The columns are the types' schemas', which libstore's
    // readers read given only the instrument's precisions.
    //
    // What is recorded is add()ed before start(), an instrument's data at a time, to files of
    // its own: under the directory, one of the instrument's id, the files named for its symbol
    // and the data, as "BTCUSDT-LINEAR.BYBIT/BTCUSDT-LINEAR_trades_20261101_10.parquet".
    // Items of anything not added are counted, not written.
    //
    // add(), start(), record() and stats() are for one thread, the feed's loop; take_errors()
    // for any.
    class MarketCollector final {
    public:
        using Recorder = store::AsyncRecorder<TradeTick, QuoteTick, OrderBookDeltas, FundingRate, Liquidation>;

        explicit MarketCollector(MarketCollectorConfig config);

        MarketCollector(const MarketCollector&) = delete;
        MarketCollector& operator=(const MarketCollector&) = delete;

        // Before start(): records `data` of `instrument`, at its precisions. Fails for bars,
        // which are made of the trades, for data of the instrument added already, once started,
        // and for a period the files cannot be cut to.
        [[nodiscard]]
        std::expected<void, CollectorError> add(const Instrument& instrument, adapter::FeedData data);

        // Starts the writing thread; items recorded before wait for it.
        void start();

        // Queues the item for its file, if its instrument's data of its kind was added.
        void record(const TradeTick& trade);
        void record(const QuoteTick& quote);
        void record(const OrderBookDeltas& book);
        void record(const FundingRate& funding);
        void record(const Liquidation& liquidation);

        // Writes everything recorded before, closes every file, giving it its name, and stops
        // the thread: the first error closing a file, all of which take_errors() has too.
        [[nodiscard]]
        std::expected<void, store::StoreError> close() {
            return _recorder.close();
        }

        // The errors writing since the last call, oldest first.
        [[nodiscard]]
        std::vector<store::StoreError> take_errors() {
            return _recorder.take_errors();
        }

        [[nodiscard]]
        MarketCollectorStats stats() const noexcept;

        // The directory `instrument`'s files go to.
        [[nodiscard]]
        std::filesystem::path directory_of(const InstrumentId& instrument) const;

        // Calls `visit(instrument id, data, seen)` for each kind of each instrument's data that
        // was added, with what record() was given of it since: for what watches the recording.
        template<typename Visit>
        void each_seen(Visit&& visit) const {
            for (const auto& [id, sinks]: _sinks) {
                const bool added[]{sinks.trades.has_value(), sinks.quotes.has_value(), sinks.books.has_value(), sinks.funding.has_value(), sinks.liquidations.has_value()};
                for (std::size_t i = 0; i < sinks.seen.size(); ++i) {
                    if (added[i]) {
                        visit(id.view(), static_cast<store::RecordedData>(i), sinks.seen[i]);
                    }
                }
            }
        }

    private:
        // What record() writes each kind of an instrument's data to, if it was added.
        struct Sinks final {
            std::optional<Recorder::Sink<TradeTick>> trades;
            std::optional<Recorder::Sink<QuoteTick>> quotes;
            std::optional<Recorder::Sink<OrderBookDeltas>> books;
            std::optional<Recorder::Sink<FundingRate>> funding;
            std::optional<Recorder::Sink<Liquidation>> liquidations;
            std::array<DataSeen, 5> seen{}; // by store::RecordedData
        };

        template<typename T>
        void record(const T& item, std::optional<Recorder::Sink<T>> Sinks::* sink, store::RecordedData data);

        MarketCollectorConfig _config;
        CStringMap<Sinks> _sinks; // by instrument id, unchanged once started
        bool _started = false;
        std::uint64_t _recorded = 0;
        std::uint64_t _unrecorded = 0;
        Recorder _recorder; // last: its thread stops first
    };
}
