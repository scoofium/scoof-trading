#include "adapter/bybit/details/HistoryLoader.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/bybit/details/MarketConverter.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/bybit/protocol/parser/RestParser.h"

namespace scoof::adapter::bybit::details {
    namespace {
        using adapter::details::history_error;

        // The most recent trades Bybit sends: fewer for spot.
        constexpr unsigned SPOT_TRADES = 60;
        constexpr unsigned OTHER_TRADES = 1000;

        // What `parsed`, a parsed REST response, holds, or why it is not usable.
        template<typename Response>
        auto response_of(const std::expected<Response, protocol::ParseError>& parsed) {
            return adapter::details::response_of<HistoryErrc>(parsed, [](const Response& response) {
                return std::format("retCode {}: {}", response.ret_code, response.ret_msg);
            });
        }
    }

    struct HistoryLoader::BarsRun final {
        std::uint64_t id = 0;
        api::Category category = api::Category::Linear;
        std::string symbol;
        api::KlineInterval interval = api::KlineInterval::Minute1;
        const BarType* bar_type = nullptr;
        HistoryQuery query;
        HistoryDone<Bar> done;
        bool started = false;
        std::optional<std::chrono::milliseconds> page_end; // of the next page
        std::size_t page_size = 0;                         // of the page asked for last
        std::vector<Bar> newest_first;
        api::RestParser parser;
    };

    struct HistoryLoader::TradesRun final {
        std::uint64_t id = 0;
        api::Category category = api::Category::Linear;
        std::string symbol;
        HistoryQuery query;
        HistoryDone<TradeTick> done;
        bool started = false;
        api::RestParser parser;
    };

    HistoryLoader::HistoryLoader(RestFetch fetch, const Instruments& instruments, Clock clock):
        _fetch(std::move(fetch)),
        _instruments(instruments),
        _clock(std::move(clock)) {}

    HistoryLoader::~HistoryLoader() = default;

    void HistoryLoader::bars(const api::Category category, std::string symbol, const api::KlineInterval interval, const BarType& bar_type, const HistoryQuery query,
                             HistoryDone<Bar> done) {
        const auto run = std::make_shared<BarsRun>();
        run->category = category;
        run->symbol = std::move(symbol);
        run->interval = interval;
        run->bar_type = &bar_type;
        run->query = query;
        run->done = std::move(done);
        _bars.add(run);
        if (_ready) {
            start(run);
        }
    }

    void HistoryLoader::trades(const api::Category category, std::string symbol, const HistoryQuery query, HistoryDone<TradeTick> done) {
        const auto run = std::make_shared<TradesRun>();
        run->category = category;
        run->symbol = std::move(symbol);
        run->query = query;
        run->done = std::move(done);
        _trades.add(run);
        if (_ready) {
            start(run);
        }
    }

    void HistoryLoader::ready() {
        _ready = true;
        // Each may end at once, changing the registries, and its `done` may ask for more.
        const auto bars = _bars.waiting();
        const auto trades = _trades.waiting();
        for (const auto& run: bars) {
            start(run);
        }
        for (const auto& run: trades) {
            start(run);
        }
    }

    void HistoryLoader::cancel() {
        const HistoryError cancelled{.errc = HistoryErrc::cancelled, .detail = "reset"};
        _bars.cancel(cancelled);
        _trades.cancel(cancelled);
    }

    template<typename Run>
    const Instrument* HistoryLoader::instrument(adapter::details::HistoryRuns<Run>& runs, const std::shared_ptr<Run>& run) {
        const auto id = instrument_id(run->category, run->symbol);
        const Instrument* found = id ? _instruments.find(*id) : nullptr;
        if (found == nullptr) {
            runs.finish(run, history_error(HistoryErrc::unknown_instrument, run->symbol));
        }
        return found;
    }

    void HistoryLoader::start(const std::shared_ptr<BarsRun>& run) {
        if (std::exchange(run->started, true) || instrument(_bars, run) == nullptr) {
            return;
        }
        if (run->query.limit == 0u) {
            return _bars.finish(run, std::vector<Bar>{});
        }
        // Paging goes backwards from the end, so a start alone needs one: now.
        run->page_end = run->query.end ? run->query.end : run->query.start ? std::optional(adapter::now(_clock).since_epoch()) : std::nullopt;
        fetch_klines(run);
    }

    void HistoryLoader::fetch_klines(const std::shared_ptr<BarsRun>& run) {
        const std::size_t wanted = run->query.limit ? *run->query.limit - run->newest_first.size() : KLINE_PAGE;
        run->page_size = std::min(wanted, KLINE_PAGE);
        const std::weak_ptr<BarsRun> weak = run;
        _fetch(api::kline_target(run->category, run->symbol, run->interval, run->query.start, run->page_end, static_cast<unsigned>(run->page_size)),
               [this, weak](const https::HttpsResult& result) {
                   // Gone when the request ended, or the loader was destroyed, meanwhile.
                   if (const auto alive = weak.lock()) {
                       on_klines(alive, result);
                   }
               });
    }

    void HistoryLoader::on_klines(const std::shared_ptr<BarsRun>& run, const https::HttpsResult& result) {
        const auto body = adapter::details::body_of<HistoryErrc>(result);
        if (!body) {
            return _bars.finish(run, history_error(body.error()));
        }
        const auto parsed = run->parser.kline_history(*body);
        const auto history = response_of(parsed);
        if (!history) {
            return _bars.finish(run, history_error(history.error()));
        }
        const Instrument* found = instrument(_bars, run);
        if (found == nullptr) {
            return;
        }

        // Newest first, as Bybit lists them. The newest may still be open: by the server's
        // clock it ends after now.
        const auto& klines = (*history)->result.klines;
        const auto length = run->bar_type->spec().interval();
        const auto ts_local = adapter::now(_clock);
        const auto server_now = parsed->time.count() != 0 ? parsed->time : ts_local;
        const auto full = [&] { return run->query.limit && run->newest_first.size() >= *run->query.limit; };
        for (const auto& kline: klines) {
            if (full()) {
                break;
            }
            if (kline.start + length > server_now) {
                continue;
            }
            if (auto bar = to_bar(spec_of(*found), *run->bar_type, kline, length, ts_local)) {
                run->newest_first.push_back(*bar);
            }
        }

        // The next page ends before this one's oldest kline, unless there is no more to fetch.
        const bool latest_only = !run->query.start && !run->query.limit;
        const bool short_page = klines.size() < run->page_size;
        const auto oldest = klines.empty() ? std::chrono::milliseconds{} : std::ranges::min(klines, {}, &api::HistoricalKline::start).start;
        const bool reached_start = run->query.start && oldest <= *run->query.start;
        if (full() || latest_only || short_page || reached_start) {
            std::ranges::reverse(run->newest_first);
            return _bars.finish(run, std::move(run->newest_first));
        }
        run->page_end = oldest - std::chrono::milliseconds(1);
        fetch_klines(run);
    }

    void HistoryLoader::start(const std::shared_ptr<TradesRun>& run) {
        if (std::exchange(run->started, true) || instrument(_trades, run) == nullptr) {
            return;
        }
        if (run->query.limit == 0u) {
            return _trades.finish(run, std::vector<TradeTick>{});
        }
        // Bybit has no range for trades: ask for all it keeps, then pick.
        const unsigned most = run->category == api::Category::Spot ? SPOT_TRADES : OTHER_TRADES;
        const std::weak_ptr<TradesRun> weak = run;
        _fetch(api::recent_trade_target(run->category, run->symbol, most), [this, weak](const https::HttpsResult& result) {
            if (const auto alive = weak.lock()) {
                on_trades(alive, result);
            }
        });
    }

    void HistoryLoader::on_trades(const std::shared_ptr<TradesRun>& run, const https::HttpsResult& result) {
        const auto body = adapter::details::body_of<HistoryErrc>(result);
        if (!body) {
            return _trades.finish(run, history_error(body.error()));
        }
        const auto parsed = run->parser.recent_trades(*body);
        const auto recent = response_of(parsed);
        if (!recent) {
            return _trades.finish(run, history_error(recent.error()));
        }
        const Instrument* found = instrument(_trades, run);
        if (found == nullptr) {
            return;
        }

        const auto ts_local = adapter::now(_clock);
        std::vector<TradeTick> ticks;
        ticks.reserve((*recent)->result.trades.size());
        for (const auto& trade: (*recent)->result.trades) {
            if (auto tick = to_trade(spec_of(*found), trade, ts_local)) {
                ticks.push_back(*tick);
            }
        }
        _trades.finish(run, adapter::details::select_trades(std::move(ticks), run->query));
    }
}
