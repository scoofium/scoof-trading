#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/enums/KlineInterval.h"
#include "adapter/common/Clock.h"
#include "adapter/common/details/HistoryRuns.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "adapter/common/rest/RestFetch.h"
#include "model/bar/Bar.h"
#include "model/instrument/Instruments.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter::bybit::details {
    // Fetches history over Bybit's REST API: klines as bars, recent trades as trade ticks. A
    // request waits until ready(), as its data is converted at the instrument's precision.
    // Runs on the loop the RestFetch calls back on; not thread-safe.
    class HistoryLoader final {
    public:
        // The most klines Bybit sends at once.
        static constexpr std::size_t KLINE_PAGE = 1000;

        // `instruments` must outlive the loader; `clock` stamps the data as received. Destroying
        // it forgets every request, without calling its `done`.
        HistoryLoader(RestFetch fetch, const Instruments& instruments, Clock clock);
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

        // The instrument of `run`, one of `runs`; null, ending it, if it is not loaded.
        template<typename Run>
        const Instrument* instrument(adapter::details::HistoryRuns<Run>& runs, const std::shared_ptr<Run>& run);

        void start(const std::shared_ptr<BarsRun>& run);
        void start(const std::shared_ptr<TradesRun>& run);
        void fetch_klines(const std::shared_ptr<BarsRun>& run);
        void on_klines(const std::shared_ptr<BarsRun>& run, const https::HttpsResult& result);
        void on_trades(const std::shared_ptr<TradesRun>& run, const https::HttpsResult& result);

        RestFetch _fetch;
        const Instruments& _instruments;
        Clock _clock;
        bool _ready = false;
        adapter::details::HistoryRuns<BarsRun> _bars;
        adapter::details::HistoryRuns<TradesRun> _trades;
    };
}
