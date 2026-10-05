#include "HistoryLoader.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "bybit/Endpoints.h"
#include "bybit/Symbology.h"
#include "bybit/details/MarketConverter.h"
#include "bybit/parser/RestParser.h"

namespace scoof::adapter::bybit::details {
    namespace {
        // The most recent trades Bybit sends: fewer for spot.
        constexpr unsigned SPOT_TRADES = 60;
        constexpr unsigned OTHER_TRADES = 1000;

        std::unexpected<HistoryError> error(const HistoryErrc errc, std::string detail) {
            return std::unexpected(HistoryError{.errc = errc, .detail = std::move(detail)});
        }

        // The body of a 200 response, or why there is none.
        std::expected<std::string_view, HistoryError> body_of(const https::HttpsResult& result) {
            if (!result) {
                return error(HistoryErrc::request_failed, std::format("{} ({})", result.error().error.message(), result.error().cause.message()));
            }
            if (result->status != 200) {
                return error(HistoryErrc::http_error, std::format("HTTP {}: {}", result->status, std::string_view(result->body).substr(0, 200)));
            }
            return std::string_view(result->body);
        }

        // What `parsed`, a parsed REST response, holds, or why it is not usable.
        template<typename Parsed>
        std::expected<const decltype(Parsed::value_type::result)*, HistoryError> result_of(const Parsed& parsed) {
            if (!parsed) {
                return error(HistoryErrc::invalid_response, std::format("{} at '{}'", to_string(parsed.error().errc), parsed.error().field));
            }
            if (!parsed->ok()) {
                return error(HistoryErrc::rejected, std::format("retCode {}: {}", parsed->ret_code, parsed->ret_msg));
            }
            return &parsed->result;
        }

        bool in_range(const HistoryQuery& query, const std::chrono::milliseconds time) noexcept {
            return (!query.start || time >= *query.start) && (!query.end || time <= *query.end);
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
        auto run = std::make_shared<BarsRun>();
        run->id = _next_id++;
        run->category = category;
        run->symbol = std::move(symbol);
        run->interval = interval;
        run->bar_type = &bar_type;
        run->query = query;
        run->done = std::move(done);
        _bars.emplace(run->id, run);
        if (_ready) {
            start(run);
        }
    }

    void HistoryLoader::trades(const api::Category category, std::string symbol, const HistoryQuery query, HistoryDone<TradeTick> done) {
        auto run = std::make_shared<TradesRun>();
        run->id = _next_id++;
        run->category = category;
        run->symbol = std::move(symbol);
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
        const auto id = instrument_id(run->category, run->symbol);
        if (!id || _instruments.find(*id) == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->symbol));
        }
        if (run->query.limit == 0u) {
            return finish(run, std::vector<Bar>{});
        }
        // Paging goes backwards from the end, so a start alone needs one: now.
        run->page_end = run->query.end ? run->query.end : run->query.start ? std::optional(_clock()) : std::nullopt;
        fetch_klines(run);
    }

    void HistoryLoader::fetch_klines(const std::shared_ptr<BarsRun>& run) {
        const std::size_t wanted = run->query.limit ? *run->query.limit - run->newest_first.size() : KLINE_PAGE;
        run->page_size = std::min(wanted, KLINE_PAGE);
        const std::weak_ptr<BarsRun> weak = run;
        _fetch(api::kline_target(run->category, run->symbol, run->interval, run->query.start, run->page_end, static_cast<unsigned>(run->page_size)),
               [this, weak](https::HttpsResult result) {
                   // Gone when the request ended, or the loader was destroyed, meanwhile.
                   if (const auto alive = weak.lock()) {
                       on_klines(alive, std::move(result));
                   }
               });
    }

    void HistoryLoader::on_klines(const std::shared_ptr<BarsRun>& run, https::HttpsResult result) {
        const auto body = body_of(result);
        if (!body) {
            return finish(run, std::unexpected(body.error()));
        }
        const auto parsed = run->parser.kline_history(*body);
        const auto history = result_of(parsed);
        if (!history) {
            return finish(run, std::unexpected(history.error()));
        }
        const auto id = instrument_id(run->category, run->symbol);
        const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
        if (instrument == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->symbol));
        }

        // Newest first, as Bybit lists them. The newest may still be open: by the server's
        // clock it ends after now.
        const auto& klines = (*history)->klines;
        const auto length = run->bar_type->spec().interval();
        const auto server_now = parsed->time.count() != 0 ? parsed->time : _clock();
        const auto ts_init = _clock();
        const auto full = [&] { return run->query.limit && run->newest_first.size() >= *run->query.limit; };
        for (const auto& kline: klines) {
            if (full()) {
                break;
            }
            if (kline.start + length > server_now) {
                continue;
            }
            if (auto bar = to_bar(spec_of(*instrument), *run->bar_type, kline, length, ts_init)) {
                run->newest_first.push_back(*bar);
            }
        }

        // The next page ends before this one's oldest kline, unless there is no more to fetch.
        const bool latest_only = !run->query.start && !run->query.limit;
        const bool short_page = klines.size() < run->page_size;
        const auto oldest = klines.empty() ? std::chrono::milliseconds{} : std::ranges::min(klines, {}, &api::HistoricalKline::start).start;
        const bool reached_start = run->query.start && oldest <= *run->query.start;
        if (full() || latest_only || short_page || reached_start) {
            std::vector<Bar> bars;
            bars.reserve(run->newest_first.size());
            for (auto it = run->newest_first.rbegin(); it != run->newest_first.rend(); ++it) {
                bars.push_back(*it); // Bar refers to its type, so it cannot be assigned, and sorted
            }
            return finish(run, std::move(bars));
        }
        run->page_end = oldest - std::chrono::milliseconds(1);
        fetch_klines(run);
    }

    void HistoryLoader::start(const std::shared_ptr<TradesRun>& run) {
        if (run->started) {
            return;
        }
        run->started = true;
        const auto id = instrument_id(run->category, run->symbol);
        if (!id || _instruments.find(*id) == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->symbol));
        }
        if (run->query.limit == 0u) {
            return finish(run, std::vector<TradeTick>{});
        }
        // Bybit has no range for trades: ask for all it keeps, then pick.
        const unsigned most = run->category == api::Category::Spot ? SPOT_TRADES : OTHER_TRADES;
        const std::weak_ptr<TradesRun> weak = run;
        _fetch(api::recent_trade_target(run->category, run->symbol, most), [this, weak](https::HttpsResult result) {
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
        const auto parsed = run->parser.recent_trades(*body);
        const auto recent = result_of(parsed);
        if (!recent) {
            return finish(run, std::unexpected(recent.error()));
        }
        const auto id = instrument_id(run->category, run->symbol);
        const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
        if (instrument == nullptr) {
            return finish(run, error(HistoryErrc::unknown_instrument, run->symbol));
        }

        const auto ts_init = _clock();
        std::vector<TradeTick> ticks;
        ticks.reserve((*recent)->trades.size());
        for (const auto& trade: (*recent)->trades) {
            if (!in_range(run->query, trade.time)) {
                continue;
            }
            if (auto tick = to_trade(spec_of(*instrument), trade, ts_init)) {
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
