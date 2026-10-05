#include "HistoryLoader.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "common/details/HistoryResponse.h"
#include "okx/Endpoints.h"
#include "okx/Symbology.h"
#include "okx/details/MarketConverter.h"
#include "okx/parser/RestParser.h"

namespace scoof::adapter::okx::details {
    namespace {
        constexpr auto error = adapter::details::history_error;
        constexpr auto body_of = adapter::details::history_body;

        // What `parsed`, a parsed REST response, holds, or why it is not usable.
        template<typename Parsed>
        std::expected<const decltype(Parsed::value_type::data)*, HistoryError> data_of(const Parsed& parsed) {
            if (!parsed) {
                return error(HistoryErrc::invalid_response, std::format("{} at '{}'", to_string(parsed.error().errc), parsed.error().field));
            }
            if (!parsed->ok()) {
                return error(HistoryErrc::rejected, std::format("code {}: {}", parsed->code, parsed->msg));
            }
            return &parsed->data;
        }

        bool in_range(const HistoryQuery& query, const std::chrono::milliseconds time) noexcept {
            return (!query.start || time >= *query.start) && (!query.end || time <= *query.end);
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
        auto run = std::make_shared<BarsRun>();
        run->id = _next_id++;
        run->inst_id = std::move(inst_id);
        run->bar = std::move(bar);
        run->bar_type = &bar_type;
        run->interval = interval;
        run->query = query;
        run->done = std::move(done);
        _bars.emplace(run->id, run);
        if (_ready) {
            start(run);
        }
    }

    void HistoryLoader::trades(std::string inst_id, const HistoryQuery query, HistoryDone<TradeTick> done) {
        auto run = std::make_shared<TradesRun>();
        run->id = _next_id++;
        run->inst_id = std::move(inst_id);
        run->query = query;
        run->done = std::move(done);
        _trades.emplace(run->id, run);
        if (_ready) {
            start(run);
        }
    }

    void HistoryLoader::ready() {
        _ready = true;
        // Each may end at once, changing the maps, and its `done` may ask for more.
        std::vector<std::shared_ptr<BarsRun>> bars;
        for (const auto& [id, run]: _bars) {
            if (!run->started) {
                bars.push_back(run);
            }
        }
        std::vector<std::shared_ptr<TradesRun>> trades;
        for (const auto& [id, run]: _trades) {
            if (!run->started) {
                trades.push_back(run);
            }
        }
        for (const auto& run: bars) {
            start(run);
        }
        for (const auto& run: trades) {
            start(run);
        }
    }

    void HistoryLoader::cancel() {
        // Taken first, so that requests a `done` makes are kept.
        auto bars = std::move(_bars);
        auto trades = std::move(_trades);
        _bars.clear();
        _trades.clear();
        for (auto& [id, run]: bars) {
            std::move(run->done)(error(HistoryErrc::cancelled, "reset"));
        }
        for (auto& [id, run]: trades) {
            std::move(run->done)(error(HistoryErrc::cancelled, "reset"));
        }
    }

    void HistoryLoader::start(const std::shared_ptr<BarsRun>& run) {
        if (run->started) {
            return;
        }
        run->started = true;
        const auto id = instrument_id(run->inst_id);
        if (!id || _instruments.find(*id) == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->inst_id));
        }
        if (run->query.limit == 0u) {
            return finish(run, std::vector<Bar>{});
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
        _fetch(target, [this, weak](https::HttpsResult result) {
            // Gone when the request ended, or the loader was destroyed, meanwhile.
            if (const auto alive = weak.lock()) {
                on_candles(alive, std::move(result));
            }
        });
    }

    void HistoryLoader::on_candles(const std::shared_ptr<BarsRun>& run, https::HttpsResult result) {
        const auto body = body_of(result);
        if (!body) {
            return finish(run, std::unexpected(body.error()));
        }
        const auto parsed = run->parser.candles(*body);
        const auto candles = data_of(parsed);
        if (!candles) {
            return finish(run, std::unexpected(candles.error()));
        }
        const auto id = instrument_id(run->inst_id);
        const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
        if (instrument == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->inst_id));
        }

        // Newest first, as OKX lists them; the newest may still be open, which OKX says.
        const auto ts_init = _clock();
        const auto full = [&] { return run->query.limit && run->newest_first.size() >= *run->query.limit; };
        for (const auto& candle: **candles) {
            if (full()) {
                break;
            }
            if (!candle.confirm) {
                continue;
            }
            if (auto bar = to_bar(spec_of(*instrument), _sizes, run->inst_id, *run->bar_type, candle, run->interval, ts_init)) {
                run->newest_first.push_back(*bar);
            }
        }

        const auto& page = **candles;
        const bool latest_only = !run->query.start && !run->query.limit;
        const bool short_page = page.size() < run->page_size;
        const auto oldest = page.empty() ? std::optional<std::chrono::milliseconds>() : std::ranges::min(page, {}, &scoof::okx::Candle::start).start;
        const bool reached_start = run->query.start && oldest && *oldest <= *run->query.start;
        // A short page of recent candles may end where the older ones begin: those are asked next.
        const bool exhausted = short_page && run->older;
        if (full() || latest_only || reached_start || exhausted) {
            std::ranges::reverse(run->newest_first);
            return finish(run, std::move(run->newest_first));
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
        if (run->started) {
            return;
        }
        run->started = true;
        const auto id = instrument_id(run->inst_id);
        if (!id || _instruments.find(*id) == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->inst_id));
        }
        if (run->query.limit == 0u) {
            return finish(run, std::vector<TradeTick>{});
        }
        // OKX has no range for these: ask for all it keeps, then pick.
        const std::weak_ptr<TradesRun> weak = run;
        _fetch(scoof::okx::trades_target(run->inst_id, TRADES), [this, weak](https::HttpsResult result) {
            if (const auto alive = weak.lock()) {
                on_trades(alive, std::move(result));
            }
        });
    }

    void HistoryLoader::on_trades(const std::shared_ptr<TradesRun>& run, https::HttpsResult result) {
        const auto body = body_of(result);
        if (!body) {
            return finish(run, std::unexpected(body.error()));
        }
        const auto parsed = run->parser.trades(*body);
        const auto trades = data_of(parsed);
        if (!trades) {
            return finish(run, std::unexpected(trades.error()));
        }
        const auto id = instrument_id(run->inst_id);
        const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
        if (instrument == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->inst_id));
        }

        const auto ts_init = _clock();
        std::vector<TradeTick> ticks;
        ticks.reserve((*trades)->size());
        for (const auto& trade: **trades) {
            if (!in_range(run->query, trade.ts)) {
                continue;
            }
            if (auto tick = to_trade(spec_of(*instrument), _sizes, trade, ts_init)) {
                ticks.push_back(*tick);
            }
        }
        std::ranges::stable_sort(ticks, {}, &TradeTick::ts_event);
        if (run->query.limit && ticks.size() > *run->query.limit) {
            ticks.erase(ticks.begin(), ticks.end() - static_cast<std::ptrdiff_t>(*run->query.limit));
        }
        finish(run, std::move(ticks));
    }

    void HistoryLoader::finish(const std::shared_ptr<BarsRun>& run, HistoryOutcome<Bar> outcome) {
        // Held here, as erasing may drop the map's, which `run` may be.
        const auto held = run;
        if (_bars.erase(held->id) == 0) {
            return; // already ended
        }
        std::move(held->done)(std::move(outcome));
    }

    void HistoryLoader::finish(const std::shared_ptr<TradesRun>& run, HistoryOutcome<TradeTick> outcome) {
        const auto held = run;
        if (_trades.erase(held->id) == 0) {
            return;
        }
        std::move(held->done)(std::move(outcome));
    }
}
