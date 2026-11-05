#include "adapter/okx/details/HistoryLoader.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/okx/details/MarketConverter.h"
#include "adapter/okx/instrument/Symbology.h"
#include "protocol/okx/Endpoints.h"
#include "protocol/okx/parser/RestParser.h"

namespace scoof::adapter::okx::details {
    namespace {
        using adapter::details::history_error;

        // What `parsed`, a parsed REST response, holds, or why it is not usable.
        template<typename Response>
        auto response_of(const std::expected<Response, protocol::ParseError>& parsed) {
            return adapter::details::response_of<HistoryErrc>(parsed, [](const Response& response) {
                return std::format("code {}: {}", response.code, response.msg);
            });
        }
    }

    struct HistoryLoader::BarsRun final {
        std::uint64_t id = 0;
        std::string inst_id;
        std::string bar;
        const BarType* bar_type = nullptr;
        std::chrono::milliseconds interval{};
        HistoryQuery query;
        HistoryDone<Bar> done;
        bool started = false;
        bool older = false; // past OKX's recent candles, into its older ones
        std::optional<std::chrono::milliseconds> page_end; // the latest start of the next page
        std::size_t page_size = 0;                         // of the page asked for last
        std::vector<Bar> newest_first;
        scoof::okx::RestParser parser;
    };

    struct HistoryLoader::TradesRun final {
        std::uint64_t id = 0;
        std::string inst_id;
        HistoryQuery query;
        HistoryDone<TradeTick> done;
        bool started = false;
        scoof::okx::RestParser parser;
    };

    HistoryLoader::HistoryLoader(RestFetch fetch, const Instruments& instruments, const ContractSizes& sizes, Clock clock):
        _fetch(std::move(fetch)),
        _instruments(instruments),
        _sizes(sizes),
        _clock(std::move(clock)) {}

    HistoryLoader::~HistoryLoader() = default;

    void HistoryLoader::bars(std::string inst_id, std::string bar, const BarType& bar_type, const std::chrono::milliseconds interval, const HistoryQuery query,
                             HistoryDone<Bar> done) {
        const auto run = std::make_shared<BarsRun>();
        run->inst_id = std::move(inst_id);
        run->bar = std::move(bar);
        run->bar_type = &bar_type;
        run->interval = interval;
        run->query = query;
        run->done = std::move(done);
        _bars.add(run);
        if (_ready) {
            start(run);
        }
    }

    void HistoryLoader::trades(std::string inst_id, const HistoryQuery query, HistoryDone<TradeTick> done) {
        const auto run = std::make_shared<TradesRun>();
        run->inst_id = std::move(inst_id);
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
        const auto id = instrument_id(run->inst_id);
        const Instrument* found = id ? _instruments.find(*id) : nullptr;
        if (found == nullptr) {
            runs.finish(run, history_error(HistoryErrc::unknown_instrument, run->inst_id));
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
        run->page_end = run->query.end;
        fetch_candles(run);
    }

    void HistoryLoader::fetch_candles(const std::shared_ptr<BarsRun>& run) {
        const std::size_t wanted = run->query.limit ? *run->query.limit - run->newest_first.size() : RECENT_PAGE;
        run->page_size = std::min(wanted, run->older ? HISTORY_PAGE : RECENT_PAGE);
        // OKX's `after` keeps what started before it, `before` what started after it.
        const auto after = run->page_end ? std::optional(*run->page_end + std::chrono::milliseconds(1)) : std::nullopt;
        const auto before = run->query.start ? std::optional(*run->query.start - std::chrono::milliseconds(1)) : std::nullopt;
        const auto limit = static_cast<unsigned>(run->page_size);
        const auto target = run->older ? scoof::okx::history_candles_target(run->inst_id, run->bar, after, before, limit)
                                       : scoof::okx::candles_target(run->inst_id, run->bar, after, before, limit);
        const std::weak_ptr<BarsRun> weak = run;
        _fetch(target, [this, weak](const https::HttpsResult& result) {
            // Gone when the request ended, or the loader was destroyed, meanwhile.
            if (const auto alive = weak.lock()) {
                on_candles(alive, result);
            }
        });
    }

    void HistoryLoader::on_candles(const std::shared_ptr<BarsRun>& run, const https::HttpsResult& result) {
        const auto body = adapter::details::body_of<HistoryErrc>(result);
        if (!body) {
            return _bars.finish(run, history_error(body.error()));
        }
        const auto parsed = run->parser.candles(*body);
        const auto candles = response_of(parsed);
        if (!candles) {
            return _bars.finish(run, history_error(candles.error()));
        }
        const Instrument* found = instrument(_bars, run);
        if (found == nullptr) {
            return;
        }

        // Newest first, as OKX lists them; the newest may still be open, which OKX says.
        const auto& page = (*candles)->data;
        const auto ts_local = adapter::now(_clock);
        const auto full = [&] { return run->query.limit && run->newest_first.size() >= *run->query.limit; };
        for (const auto& candle: page) {
            if (full()) {
                break;
            }
            if (!candle.confirm) {
                continue;
            }
            if (auto bar = to_bar(spec_of(*found), _sizes, run->inst_id, *run->bar_type, candle, run->interval, ts_local)) {
                run->newest_first.push_back(*bar);
            }
        }

        const bool latest_only = !run->query.start && !run->query.limit;
        const bool short_page = page.size() < run->page_size;
        const auto oldest = page.empty() ? std::optional<std::chrono::milliseconds>() : std::ranges::min(page, {}, &scoof::okx::Candle::start).start;
        const bool reached_start = run->query.start && oldest && *oldest <= *run->query.start;
        // A short page of recent candles may end where the older ones begin: those are asked next.
        const bool exhausted = short_page && run->older;
        if (full() || latest_only || reached_start || exhausted) {
            std::ranges::reverse(run->newest_first);
            return _bars.finish(run, std::move(run->newest_first));
        }
        if (short_page) {
            run->older = true;
        }
        if (oldest) {
            run->page_end = *oldest - std::chrono::milliseconds(1);
        }
        fetch_candles(run);
    }

    void HistoryLoader::start(const std::shared_ptr<TradesRun>& run) {
        if (std::exchange(run->started, true) || instrument(_trades, run) == nullptr) {
            return;
        }
        if (run->query.limit == 0u) {
            return _trades.finish(run, std::vector<TradeTick>{});
        }
        // OKX has no range for these: ask for all it keeps, then pick.
        const std::weak_ptr<TradesRun> weak = run;
        _fetch(scoof::okx::trades_target(run->inst_id, TRADES), [this, weak](const https::HttpsResult& result) {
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
        const auto parsed = run->parser.trades(*body);
        const auto trades = response_of(parsed);
        if (!trades) {
            return _trades.finish(run, history_error(trades.error()));
        }
        const Instrument* found = instrument(_trades, run);
        if (found == nullptr) {
            return;
        }

        const auto ts_local = adapter::now(_clock);
        std::vector<TradeTick> ticks;
        ticks.reserve((*trades)->data.size());
        for (const auto& trade: (*trades)->data) {
            if (auto tick = to_trade(spec_of(*found), _sizes, trade, ts_local)) {
                ticks.push_back(*tick);
            }
        }
        _trades.finish(run, adapter::details::select_trades(std::move(ticks), run->query));
    }
}
