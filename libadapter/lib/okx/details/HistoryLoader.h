#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

#include "TradeTick.h"
#include "bar/Bar.h"
#include "common/HistoryOutcome.h"
#include "common/HistoryQuery.h"
#include "common/RestFetch.h"
#include "instrument/Instruments.h"
#include "okx/ContractSizes.h"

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

        using Clock = std::function<std::chrono::milliseconds()>;

        // The registries must outlive the loader; `clock` stamps the data as received.
        HistoryLoader(RestFetch fetch, const Instruments& instruments, const ContractSizes& sizes, Clock clock);

        // Forgets every request, without calling its `done`.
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

        void start(const std::shared_ptr<BarsRun>& run);
        void start(const std::shared_ptr<TradesRun>& run);
        void fetch_candles(const std::shared_ptr<BarsRun>& run);
        void on_candles(const std::shared_ptr<BarsRun>& run, https::HttpsResult result);
        void on_trades(const std::shared_ptr<TradesRun>& run, https::HttpsResult result);
        void finish(const std::shared_ptr<BarsRun>& run, HistoryOutcome<Bar> outcome);
        void finish(const std::shared_ptr<TradesRun>& run, HistoryOutcome<TradeTick> outcome);

        RestFetch _fetch;
        const Instruments& _instruments;
        const ContractSizes& _sizes;
        Clock _clock;
        bool _ready = false;
        std::uint64_t _next_id = 0;
        // The requests waiting or fetching, by id; their fetches hold them weakly.
        std::unordered_map<std::uint64_t, std::shared_ptr<BarsRun>> _bars;
        std::unordered_map<std::uint64_t, std::shared_ptr<TradesRun>> _trades;
    };
}
