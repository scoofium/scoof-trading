#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <csignal>
#include <cstddef>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/history/HistoryErrc.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "downloader/BarsFile.h"
#include "downloader/BarsInADay.h"
#include "downloader/DayDownload.h"
#include "downloader/DownloadConfig.h"
#include "downloader/DownloadLog.h"
#include "downloader/DownloadPlan.h"
#include "downloader/DownloadResult.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/Instruments.h"

namespace scoof::downloader {
    // A venue's MarketFeed, as a download uses it: Bybit's and OKX's alike.
    template<typename Feed>
    concept BarHistoryFeed = requires(Feed& feed, const Feed& view, const std::string_view key, const adapter::HistoryQuery query, adapter::HistoryDone<Bar> done) {
        feed.start();
        feed.reset();
        { view.ready() } -> std::convertible_to<bool>;
        { feed.request_bars(key, query, std::move(done)) } -> std::same_as<bool>;
    };

    // The callbacks of a venue's MarketFeed for a download, which subscribes to nothing, so
    // that all there is to hear of is loading its instruments, which it tries until it can. So
    // a venue out of reach is said here, while the download waits for it. `LoadError` is the
    // venue's InstrumentLoadError. `log` must outlive the feed.
    template<typename LoadError>
    [[nodiscard]]
    adapter::MarketFeedCallbacks<LoadError> download_callbacks(const DownloadLog& log) {
        return adapter::MarketFeedCallbacks<LoadError>{
            .on_instrument_error = [&log](const LoadError& error) {
                if (log.error) {
                    log.error(std::format("loading the instruments failed, trying again: {}", error.detail));
                }
            },
        };
    }

    // What to ask a feed for `day`: the bars that open on it, whose ends the query includes.
    [[nodiscard]]
    inline adapter::HistoryQuery day_query(const std::chrono::sys_days day) {
        using std::chrono::milliseconds;
        const auto start = std::chrono::duration_cast<milliseconds>(day.time_since_epoch());
        return adapter::HistoryQuery{.start = start, .end = start + std::chrono::days(1) - milliseconds(1)};
    }

    // How long to wait before trying again for the `attempt`th time, from 1.
    [[nodiscard]]
    inline std::chrono::milliseconds retry_wait(const DownloadConfig& config, const unsigned attempt) {
        std::chrono::milliseconds wait = config.retry_wait;
        for (unsigned i = 1; i < attempt && wait < config.longest_wait; ++i) {
            wait *= 2;
        }
        return std::min(wait, config.longest_wait);
    }

    namespace details {
        // One download's state, on the stack of run_download(), which it does not outlive: what
        // it asks of the feed and its timers calls back to it, each on the loop, and each is
        // gone before it is.
        template<BarHistoryFeed Feed>
        class DownloadRun final {
        public:
            DownloadRun(const io::IOContext& context, Feed& feed, const Instruments& instruments, const DownloadPlan& plan, const DownloadConfig& config, const DownloadLog& log):
                _context(context),
                _feed(feed),
                _instruments(instruments),
                _plan(plan),
                _config(config),
                _log(log) {}

            DownloadResult run() {
                if (_plan.days.empty()) {
                    say(_log.info, std::format("nothing to fetch: the {} days asked for are all there", _plan.already));
                    return _result;
                }
                auto signals = _context.on_signals({SIGINT, SIGTERM}, [this](int) {
                    say(_log.info, "stopped: what is written so far is kept");
                    finish();
                });
                if (!signals) {
                    say(_log.error, std::format("catching SIGINT and SIGTERM: {}", signals.error().message()));
                    _result.left = _plan.days.size();
                    return _result;
                }
                say(_log.info, std::format("{} days to fetch, {} there already", _plan.days.size(), _plan.already));
                _feed.start();
                _timer = _context.after(std::chrono::milliseconds(0), [this] { check_ready(); });
                _context.run();

                say(_log.info, std::format("{} days fetched, {} with no bars, {} short of bars; {} failed, {} refused, {} not reached", _result.fetched, _result.no_bars,
                                           _result.short_days, _result.failed, _result.refused, _result.left));
                if (_result.failed != 0 || _result.left != 0) {
                    say(_log.info, "run it again to go on: the days with their files are not fetched again");
                }
                return _result;
            }

        private:
            static void say(const std::function<void(std::string_view)>& to, const std::string& line) {
                if (to) {
                    to(line);
                }
            }

            [[nodiscard]]
            const DayDownload& day() const noexcept {
                return _plan.days[_next];
            }

            // The day being fetched, as lines of the log name it.
            [[nodiscard]]
            std::string named() const {
                const auto& type = day().bar_type;
                return std::format("[{}/{}] {} {} {:%F}", _next + 1, _plan.days.size(), type.instrument_id().value(), type.spec().to_string(), day().day);
            }

            void check_ready() {
                if (!_feed.ready()) {
                    _timer = _context.after(_config.ready_poll, [this] { check_ready(); });
                    return;
                }
                next();
            }

            // Asks for the day that is next. Called from a timer alone, never from what answered
            // the day before, as a feed may answer before it returns, and days may be many.
            void next() {
                if (_next == _plan.days.size()) {
                    finish();
                    return;
                }
                if (_instruments.find(day().bar_type.instrument_id()) == nullptr) {
                    refuse("the venue lists no such instrument");
                    return;
                }
                const bool asked = _feed.request_bars(day().bar_type.to_string(), day_query(day().day), [this](adapter::HistoryOutcome<Bar> bars) {
                    answered(std::move(bars));
                });
                if (!asked) {
                    refuse("the venue has no such bars");
                }
            }

            void answered(adapter::HistoryOutcome<Bar> bars) {
                if (_finished) { // what reset() ends: the download has ended first
                    return;
                }
                if (!bars) {
                    failed_request(bars.error());
                    return;
                }
                const Instrument* instrument = _instruments.find(day().bar_type.instrument_id());
                if (instrument == nullptr) { // looked for before asking, and lists only grow: not to be
                    refuse("the venue lists no such instrument");
                    return;
                }
                const auto expected = bars_in_a_day(day().bar_type.spec());
                if (expected && bars->size() > *expected) {
                    // Not to be tried again: it would come the same, and must not reach a file
                    // that would then be taken for whole.
                    give_up(std::format("{} bars, more than the {} a day has", bars->size(), *expected));
                    return;
                }
                if (auto written = write_bars_file(day().file, day().bar_type, *bars, *instrument); !written) {
                    give_up(written.error().detail); // the disk, which trying again soon will not mend
                    return;
                }
                fetched(bars->size(), expected);
            }

            void failed_request(const adapter::HistoryError& error) {
                using adapter::HistoryErrc;
                if (error.errc == HistoryErrc::unknown_instrument) {
                    refuse("the venue lists no such instrument");
                    return;
                }
                if (error.errc == HistoryErrc::cancelled || _attempts >= _config.retries) {
                    give_up(std::format("{}: {}", to_string(error.errc), error.detail));
                    return;
                }
                ++_attempts;
                const auto wait = retry_wait(_config, _attempts);
                say(_log.info, std::format("{}: {}: {}: trying again in {}, {} of {}", named(), to_string(error.errc), error.detail, wait, _attempts, _config.retries));
                _timer = _context.after(wait, [this] { next(); });
            }

            void fetched(const std::size_t bars, const std::optional<std::size_t> expected) {
                ++_result.fetched;
                if (expected && bars == 0) {
                    ++_result.no_bars;
                    say(_log.error, std::format("{}: no bars: delete its file if the venue should have them", named()));
                } else if (expected && bars < *expected) {
                    ++_result.short_days;
                    say(_log.error, std::format("{}: only {} of {} bars: delete its file if the venue should have them", named(), bars, *expected));
                } else {
                    say(_log.info, std::format("{}: {} bars", named(), bars));
                }
                _days_failing = 0;
                move_on();
            }

            // Gives the day up, and the whole download once too many have been in a row.
            void give_up(const std::string& why) {
                say(_log.error, std::format("{}: failed: {}", named(), why));
                ++_result.failed;
                ++_days_failing;
                if (_days_failing >= _config.give_up_after) {
                    ++_next;
                    say(_log.error, std::format("{} days in a row failed: stopping", _days_failing));
                    // From a timer, as finish() resets the feed, which may be what called here.
                    _timer = _context.after(std::chrono::milliseconds(0), [this] { finish(); });
                    return;
                }
                move_on();
            }

            // Passes over this day's instrument or bars for good, as what the venue does not
            // have it will not have on any other day either, without counting as a failure of
            // the venue. The plan keeps their days together.
            void refuse(const std::string_view why) {
                const BarType refused = day().bar_type;
                say(_log.error, std::format("{} {}: {}", refused.instrument_id().value(), refused.spec().to_string(), why));
                for (; _next < _plan.days.size() && _plan.days[_next].bar_type == refused; ++_next) {
                    ++_result.refused;
                }
                _attempts = 0;
                _timer = _context.after(std::chrono::milliseconds(0), [this] { next(); });
            }

            void move_on() {
                ++_next;
                _attempts = 0;
                _timer = _context.after(std::chrono::milliseconds(0), [this] { next(); });
            }

            // Ends the loop's run, what is not reached counted. What the feed still has under
            // way is ended here too, as nothing is there to hear of it after.
            void finish() {
                _finished = true;
                _result.left = _plan.days.size() - _next;
                _timer.cancel();
                _feed.reset();
                _context.stop();
            }

            const io::IOContext& _context;
            Feed& _feed;
            const Instruments& _instruments;
            const DownloadPlan& _plan;
            const DownloadConfig& _config;
            const DownloadLog& _log;
            DownloadResult _result;
            io::Timer _timer;
            std::size_t _next = 0;      // the day being fetched
            unsigned _attempts = 0;     // how many times it was tried again
            unsigned _days_failing = 0; // given up on since the last that was fetched
            bool _finished = false;
        };
    }

    // Fetches the days of `plan` from `feed`, one request at a time, oldest first, each written
    // to its file before the next is asked for, so that what is fetched is kept whatever comes
    // after, and running it again goes on from there. A day is what is asked for at a time, as a
    // feed gives its history only once it has all of it, and failing midway leaves none.
    //
    // A request that fails is tried again as `config` says, then the day is given up on and the
    // next asked for, until too many have failed in a row. An instrument or bars the venue does
    // not have are passed over, all their days. A day with fewer bars than it should have is
    // written, and said to `log`.
    //
    // Goes on until every day has been tried, or SIGINT or SIGTERM. Nothing is asked of the feed
    // for a plan with no days. Runs `context` on the calling thread, and the feed is reset
    // before it returns.
    template<BarHistoryFeed Feed>
    [[nodiscard]]
    DownloadResult run_download(const io::IOContext& context, Feed& feed, const Instruments& instruments, const DownloadPlan& plan, const DownloadConfig& config, const DownloadLog& log) {
        details::DownloadRun<Feed> run(context, feed, instruments, plan, config, log);
        return run.run();
    }
}
