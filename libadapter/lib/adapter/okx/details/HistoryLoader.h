#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>

#include "adapter/common/Clock.h"
#include "adapter/common/details/HistoryRuns.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "model/bar/Bar.h"
#include "model/instrument/Instruments.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter::okx::details {
    // Fetches history over OKX's REST API: candles as bars, recent trades as trade ticks. A
    // request waits until ready(), as its data is converted at the instrument's precision.
    // Runs on the loop the RestFetch calls back on; not thread-safe.
    class HistoryLoader final {
    public:
        // The most candles OKX sends at once: from its recent candles, and from older ones.
        static constexpr std::size_t RECENT_PAGE = 300;
        static constexpr std::size_t HISTORY_PAGE = 100;
        // The most trades it sends.
        static constexpr unsigned TRADES = 500;

        // The registries must outlive the loader; `clock` stamps the data as received. Destroying
        // it forgets every request, without calling its `done`.
        HistoryLoader(RestFetch fetch, const Instruments& instruments, const ContractSizes& sizes, Clock clock);
        ~HistoryLoader();

        HistoryLoader(const HistoryLoader&) = delete;
        HistoryLoader& operator=(const HistoryLoader&) = delete;

        // The closed candles of `inst_id` of `bar` matching `query`, as bars of `bar_type`, which
        // lasts `interval` and must outlive them. Pages backwards from the end: through OKX's
        // recent candles, then its older ones. Without a start or a limit, one page.
        void bars(std::string inst_id, std::string bar, const BarType& bar_type, std::chrono::milliseconds interval, HistoryQuery query, HistoryDone<Bar> done);

        // The latest trades of `inst_id`, as many as OKX serves, and of those the ones matching
        // `query`.
        void trades(std::string inst_id, HistoryQuery query, HistoryDone<TradeTick> done);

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
        void fetch_candles(const std::shared_ptr<BarsRun>& run);
        void on_candles(const std::shared_ptr<BarsRun>& run, const https::HttpsResult& result);
        void on_trades(const std::shared_ptr<TradesRun>& run, const https::HttpsResult& result);

        RestFetch _fetch;
        const Instruments& _instruments;
        const ContractSizes& _sizes;
        Clock _clock;
        bool _ready = false;
        adapter::details::HistoryRuns<BarsRun> _bars;
        adapter::details::HistoryRuns<TradesRun> _trades;
    };
}
