// Tests for run_download(): the days of a plan fetched into their files, on a feed of the test's
// own, so that what a venue answers, and when it fails, is the test's to say.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/history/HistoryErrc.h"
#include "adapter/common/history/HistoryError.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "connect/io/IOContext.h"
#include "downloader/BarsInADay.h"
#include "downloader/Download.h"
#include "downloader/DownloadConfig.h"
#include "downloader/DownloadPlan.h"
#include "downloader/DownloadResult.h"
#include "downloader/DownloaderOptions.h"
#include "model/bar/Bar.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/BarType.h"
#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/instrument/Instruments.h"
#include "output/report/RecordingReporter.h"
#include "output/report/ReportLevel.h"

namespace {
    using namespace std::chrono;
    using namespace scoof;
    using adapter::HistoryErrc;
    using adapter::HistoryError;
    using adapter::HistoryOutcome;
    using adapter::HistoryQuery;
    using downloader::DownloadConfig;
    using downloader::DownloaderOptions;
    using downloader::DownloadPlan;
    using downloader::DownloadResult;
    using downloader::plan_download;
    using downloader::run_download;

    constexpr std::string_view BTC_ID = "BTCUSDT-LINEAR.BYBIT";
    constexpr std::string_view UNLISTED_ID = "NOSUCH-LINEAR.BYBIT";
    constexpr sys_days TODAY = 2026y / November / 5d;
    constexpr sys_days FIRST = 2026y / October / 1d;
    constexpr sys_days SECOND = 2026y / October / 2d;
    constexpr sys_days THIRD = 2026y / October / 3d;
    constexpr sys_days FOURTH = 2026y / October / 4d;

    const InstrumentId BTC = *InstrumentId::from(BTC_ID);
    const InstrumentSpec BTC_SPEC = *InstrumentSpec::from(BTC, Price(1, 1), Quantity(1, 3), Quantity(1, 3));

    milliseconds at(const sys_days day) {
        return duration_cast<milliseconds>(day.time_since_epoch());
    }

    // A request the feed was given.
    struct Asked final {
        std::string key;
        HistoryQuery query;
    };

    // A feed ready a few polls after start(), which answers on the loop with what `answer` says.
    // A bar type it keeps for good, as a venue's feed does, which the bars refer to.
    class FakeFeed final {
    public:
        using Answer = std::function<HistoryOutcome<Bar>(const BarType& type, const HistoryQuery& query)>;

        explicit FakeFeed(const io::IOContext& context):
            _context(context) {}

        void start() {
            ++started;
        }

        void reset() {
            ++resets;
        }

        bool ready() const {
            return ++polls > 2;
        }

        bool request_bars(const std::string_view key, const HistoryQuery query, adapter::HistoryDone<Bar> done) {
            if (std::string(key).contains(no_bars_of)) {
                return false;
            }
            asked.push_back(Asked{std::string(key), query});
            if (on_request) {
                on_request();
            }
            const BarType& type = _types.emplace_back(*BarType::from(key));
            _context.post([this, &type, query, done = std::move(done)]() mutable {
                done(answer(type, query));
            });
            return true;
        }

        Answer answer;
        std::function<void()> on_request;
        std::string no_bars_of = "no such text in any key";
        std::vector<Asked> asked;
        int started = 0;
        int resets = 0;
        mutable int polls = 0;

    private:
        const io::IOContext& _context;
        std::deque<BarType> _types;
    };

    static_assert(downloader::BarHistoryFeed<FakeFeed>);

    // `count` bars of `type` from the start of `query`, as a venue's history gives them: closed
    // each one its length after the last, all stamped as fetched at once.
    std::vector<Bar> bars_from(const BarType& type, const HistoryQuery& query, const std::size_t count) {
        std::vector<Bar> out;
        for (std::size_t i = 0; i < count; ++i) {
            const auto closed = *query.start + type.spec().interval() * static_cast<std::int64_t>(i + 1);
            out.push_back(*Bar::from(type, Price(670000, 1), Price(670005, 1), Price(669995, 1), Price(670001, 1), Quantity(1000, 3), closed, at(TODAY)));
        }
        return out;
    }

    // As many bars as a day of them has.
    HistoryOutcome<Bar> whole_day(const BarType& type, const HistoryQuery& query) {
        return bars_from(type, query, *downloader::bars_in_a_day(type.spec()));
    }

    HistoryError venue_down() {
        return HistoryError{.errc = HistoryErrc::http_error, .detail = "status 503"};
    }

    class DownloadTest: public testing::Test {
    protected:
        DownloadTest() {
            const auto btc = *Currency::from(8, "BTC");
            const auto usdt = *Currency::from(8, "USDT");
            instruments.add(*CryptoPerpetual::from(BTC_SPEC, btc, usdt, usdt));
            feed.answer = whole_day;
        }

        void SetUp() override {
            root = std::filesystem::temp_directory_path() / std::format("scoof_download_{}", testing::UnitTest::GetInstance()->current_test_info()->name());
            std::filesystem::remove_all(root);
        }

        void TearDown() override {
            std::filesystem::remove_all(root);
        }

        // Options that ask for hourly bars from `from` through `to`, into `root`.
        [[nodiscard]]
        DownloaderOptions options(const sys_days from, const sys_days to) const {
            DownloaderOptions out;
            out.from = from;
            out.to = to;
            out.out = root;
            out.bars = {*BarSpecification::from("1-HOUR-LAST")};
            return out;
        }

        // The plan of `asked`, and its download on the fake feed.
        DownloadResult download(const DownloaderOptions& asked) {
            const auto plan = plan_download(asked, BTC_ID, TODAY);
            EXPECT_TRUE(plan) << plan.error().detail;
            return run_download(context, feed, instruments, *plan, config, reporter);
        }

        // The file of the hourly bars of BTC of `day`.
        [[nodiscard]]
        std::filesystem::path file_of(const sys_days day) const {
            return root / BTC_ID / std::format("BTCUSDT-LINEAR_bars_1-HOUR-LAST_{:%Y%m%d}_00.parquet", day);
        }

        [[nodiscard]]
        static bool said(const std::vector<std::string>& lines, const std::string_view text) {
            return std::ranges::any_of(lines, [&](const std::string& line) { return line.contains(text); });
        }

        io::IOContext context;
        FakeFeed feed{context};
        Instruments instruments;
        std::filesystem::path root;
        DownloadConfig config{.retries = 2, .retry_wait = 1ms, .longest_wait = 4ms, .give_up_after = 3, .ready_poll = 1ms};
        output::RecordingReporter reporter;

        [[nodiscard]]
        std::vector<std::string> infos() const {
            return reporter.lines(output::ReportLevel::info);
        }

        [[nodiscard]]
        std::vector<std::string> errors() const {
            return reporter.lines(output::ReportLevel::error);
        }
    };
}

TEST_F(DownloadTest, EachDayIsFetchedIntoItsFile) {
    const auto result = download(options(FIRST, SECOND));

    EXPECT_TRUE(result.complete());
    EXPECT_EQ(result.fetched, 2u);
    EXPECT_TRUE(std::filesystem::exists(file_of(FIRST)));
    EXPECT_TRUE(std::filesystem::exists(file_of(SECOND)));
    EXPECT_TRUE(errors().empty());
    EXPECT_TRUE(said(infos(), "[1/2] BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST 2026-10-01: 24 bars"));
    EXPECT_TRUE(said(infos(), "[2/2] BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST 2026-10-02: 24 bars"));
    EXPECT_EQ(feed.resets, 1);
}

TEST_F(DownloadTest, TheDaysAskedForNeitherOverlapNorLeaveAGap) {
    ASSERT_TRUE(download(options(FIRST, SECOND)).complete());

    ASSERT_EQ(feed.asked.size(), 2u);
    EXPECT_EQ(feed.asked[0].key, "BTCUSDT-LINEAR.BYBIT-1-HOUR-LAST-EXTERNAL");
    EXPECT_EQ(feed.asked[0].query.start, at(FIRST));
    EXPECT_EQ(feed.asked[0].query.end, at(SECOND) - 1ms);
    EXPECT_FALSE(feed.asked[0].query.limit);
    EXPECT_EQ(feed.asked[1].query.start, at(SECOND));
    EXPECT_EQ(feed.asked[1].query.end, at(THIRD) - 1ms);
}

TEST_F(DownloadTest, WaitsForTheFeedToLoadItsInstruments) {
    feed.on_request = [this] { EXPECT_GT(feed.polls, 2); };
    EXPECT_TRUE(download(options(FIRST, FIRST)).complete());
    EXPECT_EQ(feed.started, 1);
}

TEST_F(DownloadTest, ThereBeingNothingToFetchLeavesTheFeedAlone) {
    ASSERT_TRUE(download(options(FIRST, FIRST)).complete());
    feed.started = 0;
    feed.asked.clear();

    const auto again = download(options(FIRST, FIRST));
    EXPECT_TRUE(again.complete());
    EXPECT_EQ(again.fetched, 0u);
    EXPECT_EQ(feed.started, 0);
    EXPECT_TRUE(feed.asked.empty());
    EXPECT_TRUE(said(infos(), "nothing to fetch: the 1 days asked for are all there"));
}

TEST_F(DownloadTest, ARequestThatFailsIsTriedAgain) {
    int failures = 2;
    feed.answer = [&](const BarType& type, const HistoryQuery& query) -> HistoryOutcome<Bar> {
        if (failures-- > 0) {
            return std::unexpected(venue_down());
        }
        return whole_day(type, query);
    };

    const auto result = download(options(FIRST, FIRST));
    EXPECT_TRUE(result.complete());
    EXPECT_EQ(result.fetched, 1u);
    EXPECT_EQ(feed.asked.size(), 3u);
    EXPECT_TRUE(std::filesystem::exists(file_of(FIRST)));
    EXPECT_TRUE(said(infos(), "HTTP error: status 503: trying again in 1ms, 1 of 2"));
    EXPECT_TRUE(said(infos(), "HTTP error: status 503: trying again in 2ms, 2 of 2"));
}

TEST_F(DownloadTest, EachWaitIsTwiceTheLastUpToTheLongest) {
    const DownloadConfig waits{.retry_wait = 1s, .longest_wait = 60s};
    EXPECT_EQ(downloader::retry_wait(waits, 1), 1s);
    EXPECT_EQ(downloader::retry_wait(waits, 2), 2s);
    EXPECT_EQ(downloader::retry_wait(waits, 3), 4s);
    EXPECT_EQ(downloader::retry_wait(waits, 6), 32s);
    EXPECT_EQ(downloader::retry_wait(waits, 7), 60s);
    EXPECT_EQ(downloader::retry_wait(waits, 4'000'000'000u), 60s);
}

TEST_F(DownloadTest, ADayThatKeepsFailingIsGivenUpAndTheNextFetched) {
    feed.answer = [&](const BarType& type, const HistoryQuery& query) -> HistoryOutcome<Bar> {
        if (query.start == at(FIRST)) {
            return std::unexpected(venue_down());
        }
        return whole_day(type, query);
    };

    const auto result = download(options(FIRST, SECOND));
    EXPECT_FALSE(result.complete());
    EXPECT_EQ(result.failed, 1u);
    EXPECT_EQ(result.fetched, 1u);
    EXPECT_EQ(result.left, 0u);
    EXPECT_EQ(feed.asked.size(), 4u) << "the first and its two tries again, then the next day";
    EXPECT_FALSE(std::filesystem::exists(file_of(FIRST)));
    EXPECT_TRUE(std::filesystem::exists(file_of(SECOND)));
    EXPECT_TRUE(said(errors(), "[1/2] BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST 2026-10-01: failed: HTTP error: status 503"));
}

TEST_F(DownloadTest, TooManyDaysFailingInARowEndIt) {
    config.give_up_after = 2;
    config.retries = 0;
    feed.answer = [](const BarType&, const HistoryQuery&) -> HistoryOutcome<Bar> { return std::unexpected(venue_down()); };

    const auto result = download(options(FIRST, FOURTH));
    EXPECT_FALSE(result.complete());
    EXPECT_EQ(result.failed, 2u);
    EXPECT_EQ(result.left, 2u);
    EXPECT_EQ(feed.asked.size(), 2u);
    EXPECT_TRUE(said(errors(), "2 days in a row failed: stopping"));
    EXPECT_TRUE(said(infos(), "run it again to go on"));
}

TEST_F(DownloadTest, ADayFetchedStartsTheCountOfThoseFailingAgain) {
    config.give_up_after = 2;
    config.retries = 0;
    feed.answer = [&](const BarType& type, const HistoryQuery& query) -> HistoryOutcome<Bar> {
        if (query.start == at(FIRST) || query.start == at(THIRD)) {
            return std::unexpected(venue_down());
        }
        return whole_day(type, query);
    };

    const auto result = download(options(FIRST, FOURTH));
    EXPECT_EQ(result.failed, 2u);
    EXPECT_EQ(result.fetched, 2u);
    EXPECT_EQ(result.left, 0u);
}

TEST_F(DownloadTest, RunningItAgainGoesOnFromWhereItStopped) {
    feed.answer = [&](const BarType& type, const HistoryQuery& query) -> HistoryOutcome<Bar> {
        if (query.start == at(SECOND)) {
            return std::unexpected(venue_down());
        }
        return whole_day(type, query);
    };
    ASSERT_FALSE(download(options(FIRST, THIRD)).complete());

    feed.answer = whole_day;
    feed.asked.clear();
    const auto again = download(options(FIRST, THIRD));
    EXPECT_TRUE(again.complete());
    EXPECT_EQ(again.fetched, 1u);
    ASSERT_EQ(feed.asked.size(), 1u);
    EXPECT_EQ(feed.asked[0].query.start, at(SECOND));
}

TEST_F(DownloadTest, AnInstrumentTheVenueDoesNotListIsPassedOver) {
    auto asked = options(FIRST, SECOND);
    asked.instruments = {std::string(UNLISTED_ID), std::string(BTC_ID)};

    const auto result = download(asked);
    EXPECT_FALSE(result.complete());
    EXPECT_EQ(result.refused, 2u);
    EXPECT_EQ(result.fetched, 2u);
    EXPECT_EQ(result.failed, 0u);
    EXPECT_EQ(feed.asked.size(), 2u) << "of the other alone";
    ASSERT_EQ(errors().size(), 1u) << "said once, not for each day";
    EXPECT_EQ(errors()[0], "NOSUCH-LINEAR.BYBIT 1-HOUR-LAST: the venue lists no such instrument");
}

TEST_F(DownloadTest, BarsTheVenueDoesNotHaveArePassedOver) {
    auto asked = options(FIRST, SECOND);
    asked.bars = {*BarSpecification::from("7-MINUTE-LAST"), *BarSpecification::from("1-HOUR-LAST")};
    feed.no_bars_of = "7-MINUTE";

    const auto result = download(asked);
    EXPECT_EQ(result.refused, 2u);
    EXPECT_EQ(result.fetched, 2u);
    ASSERT_EQ(errors().size(), 1u);
    EXPECT_EQ(errors()[0], "BTCUSDT-LINEAR.BYBIT 7-MINUTE-LAST: the venue has no such bars");
}

TEST_F(DownloadTest, AnInstrumentTheHistoryDoesNotKnowIsNotAskedForAgain) {
    feed.answer = [](const BarType&, const HistoryQuery&) -> HistoryOutcome<Bar> {
        return std::unexpected(HistoryError{.errc = HistoryErrc::unknown_instrument, .detail = "BTCUSDT"});
    };

    const auto result = download(options(FIRST, SECOND));
    EXPECT_EQ(result.refused, 2u);
    EXPECT_EQ(result.failed, 0u);
    EXPECT_EQ(feed.asked.size(), 1u);
}

TEST_F(DownloadTest, ADayShortOfBarsIsWrittenAndSaid) {
    feed.answer = [](const BarType& type, const HistoryQuery& query) -> HistoryOutcome<Bar> { return bars_from(type, query, 23); };

    const auto result = download(options(FIRST, FIRST));
    EXPECT_TRUE(result.complete());
    EXPECT_EQ(result.short_days, 1u);
    EXPECT_EQ(result.fetched, 1u);
    EXPECT_TRUE(std::filesystem::exists(file_of(FIRST)));
    EXPECT_TRUE(said(errors(), "[1/1] BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST 2026-10-01: only 23 of 24 bars"));
}

TEST_F(DownloadTest, ADayOfNoBarsIsWrittenAndSaid) {
    feed.answer = [](const BarType&, const HistoryQuery&) -> HistoryOutcome<Bar> { return std::vector<Bar>{}; };

    const auto result = download(options(FIRST, FIRST));
    EXPECT_TRUE(result.complete());
    EXPECT_EQ(result.no_bars, 1u);
    EXPECT_EQ(result.short_days, 0u);
    EXPECT_TRUE(std::filesystem::exists(file_of(FIRST)));
    EXPECT_TRUE(said(errors(), "no bars: delete its file if the venue should have them"));

    feed.asked.clear();
    EXPECT_TRUE(download(options(FIRST, FIRST)).complete());
    EXPECT_TRUE(feed.asked.empty()) << "not fetched again";
}

TEST_F(DownloadTest, MoreBarsThanADayHasAreNotWritten) {
    feed.answer = [](const BarType& type, const HistoryQuery& query) -> HistoryOutcome<Bar> { return bars_from(type, query, 25); };

    const auto result = download(options(FIRST, FIRST));
    EXPECT_FALSE(result.complete());
    EXPECT_EQ(result.failed, 1u);
    EXPECT_EQ(feed.asked.size(), 1u) << "it would come the same";
    EXPECT_FALSE(std::filesystem::exists(file_of(FIRST)));
    EXPECT_TRUE(said(errors(), "25 bars, more than the 24 a day has"));
}

TEST_F(DownloadTest, BarsLongerThanADayMayHaveNoneOnADay) {
    auto asked = options(FIRST, FIRST);
    asked.bars = {*BarSpecification::from("2-DAY-LAST")};
    feed.answer = [](const BarType&, const HistoryQuery&) -> HistoryOutcome<Bar> { return std::vector<Bar>{}; };

    const auto result = download(asked);
    EXPECT_TRUE(result.complete());
    EXPECT_EQ(result.no_bars, 0u);
    EXPECT_TRUE(errors().empty());
}

TEST_F(DownloadTest, AFileThatCannotBeWrittenIsNotFetchedAgainAtOnce) {
    // A file where the instrument's directory is to go.
    std::filesystem::create_directories(root);
    std::ofstream(root / BTC_ID) << "in the way";

    const auto result = download(options(FIRST, FIRST));
    EXPECT_FALSE(result.complete());
    EXPECT_EQ(result.failed, 1u);
    EXPECT_EQ(feed.asked.size(), 1u);
}

TEST_F(DownloadTest, ASignalStopsItKeepingWhatIsWritten) {
    feed.on_request = [this] {
        if (feed.asked.size() == 2) {
            std::raise(SIGTERM);
        }
    };
    feed.answer = [&](const BarType& type, const HistoryQuery& query) -> HistoryOutcome<Bar> { return whole_day(type, query); };

    const auto result = download(options(FIRST, FOURTH));
    EXPECT_FALSE(result.complete());
    EXPECT_GE(result.fetched, 1u);
    EXPECT_EQ(result.fetched + result.left, 4u);
    EXPECT_EQ(result.failed, 0u);
    EXPECT_TRUE(std::filesystem::exists(file_of(FIRST)));
    EXPECT_TRUE(said(infos(), "stopped: what is written so far is kept"));
    EXPECT_EQ(feed.resets, 1);
}

TEST(BarsInADayTest, SaysHowManyOpenInADay) {
    const auto of = [](const std::string_view bars) { return downloader::bars_in_a_day(*BarSpecification::from(bars)); };
    EXPECT_EQ(of("1-MINUTE-LAST"), 1440u);
    EXPECT_EQ(of("5-MINUTE-LAST"), 288u);
    EXPECT_EQ(of("1-HOUR-LAST"), 24u);
    EXPECT_EQ(of("1-DAY-LAST"), 1u);
    EXPECT_EQ(of("1-SECOND-LAST"), 86400u);
}

TEST(BarsInADayTest, ADayDoesNotSayOfOthers) {
    const auto of = [](const std::string_view bars) { return downloader::bars_in_a_day(*BarSpecification::from(bars)); };
    EXPECT_FALSE(of("2-DAY-LAST"));
    EXPECT_FALSE(of("7-MINUTE-LAST"));
    EXPECT_FALSE(of("100-TICK-LAST"));
}

TEST(DownloadCallbacksTest, ALoadThatFailsIsSaid) {
    struct LoadError final {
        std::string detail;
    };
    output::RecordingReporter said;

    const auto callbacks = downloader::download_callbacks<LoadError>(said);
    callbacks.on_instrument_error(LoadError{"status 403"});
    EXPECT_EQ(said.lines(output::ReportLevel::error), std::vector<std::string>{"loading the instruments failed, trying again: status 403"});
}

TEST(DayQueryTest, IsOfTheBarsThatOpenOnTheDay) {
    // Its ends included: the first millisecond of the day, and the last.
    const auto query = downloader::day_query(sys_days(2026y / October / 1d));
    EXPECT_EQ(query.start, duration_cast<milliseconds>(sys_days(2026y / October / 1d).time_since_epoch()));
    EXPECT_EQ(query.end, duration_cast<milliseconds>(sys_days(2026y / October / 2d).time_since_epoch()) - 1ms);
}
