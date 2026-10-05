#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

#include "TradeTick.h"
#include "bar/Bar.h"
#include "bybit/enums/Category.h"
#include "bybit/enums/KlineInterval.h"
#include "common/HistoryError.h"
#include "common/HistoryOutcome.h"
#include "common/HistoryQuery.h"
#include "common/RestFetch.h"
#include "instrument/Instruments.h"

namespace scoof::adapter::bybit::details {
    // Fetches history over Bybit's REST API: klines as bars, recent trades as trade ticks. A
    // request waits until ready(), as its data is converted at the instrument's precision.
    // Runs on the loop the RestFetch calls back on; not thread-safe.
    class HistoryLoader final {
    public:
        // The most klines Bybit sends at once.
        static constexpr std::size_t KLINE_PAGE = 1000;

        using Clock = std::function<std::chrono::milliseconds()>;

        // `instruments` must outlive the loader; `clock` stamps the data as received.
        HistoryLoader(RestFetch fetch, const Instruments& instruments, Clock clock);

        // Forgets every request, without calling its `done`.
        ~HistoryLoader();

        HistoryLoader(const HistoryLoader&) = delete;
        HistoryLoader& operator=(const HistoryLoader&) = delete;

        // The closed klines of `symbol` at `interval` matching `query`, as bars of `bar_type`,
        // which must outlive them. Pages backwards from the end, KLINE_PAGE at a time; without
        // a start or a limit, the latest page only.
        void bars(scoof::bybit::Category category, std::string symbol, scoof::bybit::KlineInterval interval, const BarType& bar_type, HistoryQuery query,
                  HistoryDone<Bar> done);

        // The latest trades of `symbol`, as many as Bybit serves (1000, 60 for spot), and of
        // those the ones matching `query`.
        void trades(scoof::bybit::Category category, std::string symbol, HistoryQuery query, HistoryDone<TradeTick> done);

        // Starts the requests waiting, and from now on each as it comes.
        void ready();

        // Ends every request, waiting or fetching, with HistoryErrc::cancelled.
        void cancel();

        // Requests waiting or fetching.
        [[nodiscard]]
        std::size_t pending() const noexcept {
            return _bars.size() + _trades.size();
        }

    private:
        struct BarsRun;
        struct TradesRun;

        void start(const std::shared_ptr<BarsRun>& run);
        void start(const std::shared_ptr<TradesRun>& run);
        void fetch_klines(const std::shared_ptr<BarsRun>& run);
        void on_klines(const std::shared_ptr<BarsRun>& run, https::HttpsResult result);
        void on_trades(const std::shared_ptr<TradesRun>& run, https::HttpsResult result);
        void finish(const std::shared_ptr<BarsRun>& run, HistoryOutcome<Bar> outcome);
        void finish(const std::shared_ptr<TradesRun>& run, HistoryOutcome<TradeTick> outcome);

        RestFetch _fetch;
        const Instruments& _instruments;
        Clock _clock;
        bool _ready = false;
        std::uint64_t _next_id = 0;
        // The requests waiting or fetching, by id; their fetches hold them weakly.
        std::unordered_map<std::uint64_t, std::shared_ptr<BarsRun>> _bars;
        std::unordered_map<std::uint64_t, std::shared_ptr<TradesRun>> _trades;
    };
}
