// Tests for InstrumentPages: the venue's instruments, as the feed fetched them, kept and saved
// beside a recording, where a backtest of it finds them.

#include <gtest/gtest.h>

#include <chrono>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/rest/RestFetch.h"
#include "collector/CollectorErrc.h"
#include "collector/InstrumentPages.h"
#include "connect/https/error/HttpsFailure.h"
#include "connect/https/message/HttpsResponse.h"
#include "connect/https/message/HttpsResult.h"
#include "store/recording/RecordingFiles.h"
#include "store/recording/RecordingLayout.h"
#include "support/collector_test_support.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using collector::InstrumentPages;
    using collector::test::SOL;

    // A venue's REST host as a table of answers: a target not in it fails to connect.
    adapter::RestFetch answering(const std::map<std::string, https::HttpsResponse>& answers, std::vector<std::string>& asked) {
        return [&answers, &asked](std::string target, adapter::FetchHandler handler) {
            asked.push_back(target);
            const auto answer = answers.find(target);
            if (answer == answers.end()) {
                handler(std::unexpected(https::HttpsFailure{}));
                return;
            }
            handler(answer->second);
        };
    }

    std::string contents(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
}

TEST(InstrumentPagesTest, KeepsTheBodiesOfWhatTheFeedFetchedOfItsPath) {
    const std::map<std::string, https::HttpsResponse> answers{
        {"/v5/market/instruments-info?category=linear&limit=1000", {.status = 200, .body = "linear 1"}},
        {"/v5/market/instruments-info?category=linear&limit=1000&cursor=x", {.status = 200, .body = "linear 2"}},
        {"/v5/market/instruments-info?category=spot", {.status = 200, .body = "spot"}},
        {"/v5/market/instruments-info?category=inverse&limit=1000", {.status = 500, .body = "busy"}},
        {"/v5/market/kline?symbol=SOLUSDT", {.status = 200, .body = "klines"}},
    };
    std::vector<std::string> asked;
    InstrumentPages pages;
    const adapter::RestFetch fetch = pages.keeping(answering(answers, asked), "/v5/market/instruments-info");
    std::vector<std::string> bodies;
    for (const auto* target: {"/v5/market/instruments-info?category=linear&limit=1000", "/v5/market/kline?symbol=SOLUSDT", "/v5/market/instruments-info?category=spot",
                              "/v5/market/instruments-info?category=linear&limit=1000&cursor=x", "/v5/market/instruments-info?category=inverse&limit=1000",
                              "/v5/market/instruments-info?category=option"}) {
        fetch(target, [&bodies](https::HttpsResult result) { bodies.push_back(result ? result->body : "failed"); });
    }
    // The feed is answered as it would be without them.
    EXPECT_EQ(asked.size(), 6u);
    EXPECT_EQ(bodies, (std::vector<std::string>{"linear 1", "klines", "spot", "linear 2", "busy", "failed"}));

    // A list's pages in their order; neither an error's body nor what is of another path.
    EXPECT_EQ(pages.of("/v5/market/instruments-info?category=linear&limit=1000"), (std::vector<std::string_view>{"linear 1", "linear 2"}));
    EXPECT_EQ(pages.of("/v5/market/instruments-info?category=spot"), std::vector<std::string_view>{"spot"});
    EXPECT_TRUE(pages.of("/v5/market/instruments-info?category=inverse").empty());
    EXPECT_TRUE(pages.of("/v5/market/kline").empty());
}

TEST(InstrumentPagesTest, APageFetchedAgainIsKeptAsLastAnswered) {
    std::map<std::string, https::HttpsResponse> answers{{"/list", {.status = 200, .body = "old"}}};
    std::vector<std::string> asked;
    InstrumentPages pages;
    const adapter::RestFetch fetch = pages.keeping(answering(answers, asked), "/list");
    fetch("/list", [](https::HttpsResult) {});
    answers["/list"].body = "new";
    fetch("/list", [](https::HttpsResult) {});
    EXPECT_EQ(pages.of("/list"), std::vector<std::string_view>{"new"});
}

TEST(InstrumentPagesTest, PagesAreSavedWhereABacktestFindsThem) {
    const std::filesystem::path root = collector::test::temp_directory("collector_instruments");
    const std::filesystem::path directory = root / "SOLUSDT-LINEAR.BYBIT";
    const auto at = [](const std::chrono::hours hour) { return store::SavedAt(std::chrono::sys_days{std::chrono::year(2026) / 10 / 7}) + hour; };
    const std::vector<std::string_view> three{"one", "two", "three"};
    ASSERT_TRUE(collector::save_instruments(directory, three, at(9h)));
    // Saved again the same minute, shorter: the pages past the last go.
    const std::vector<std::string_view> two{"first", "second"};
    ASSERT_TRUE(collector::save_instruments(directory, two, at(9h)));
    // A later run's list is saved beside it.
    const std::vector<std::string_view> later{"later"};
    ASSERT_TRUE(collector::save_instruments(directory, later, at(12h)));
    EXPECT_EQ(collector::test::file_names(directory),
              (std::vector<std::string>{"instruments_20261007_0900_1.json", "instruments_20261007_0900_2.json", "instruments_20261007_1200_1.json"}));

    // With no recording yet, a backtest would take the newest.
    const auto files = store::find_recording(directory, SOL);
    ASSERT_TRUE(files) << files.error().detail;
    ASSERT_EQ(files->instruments.size(), 1u);
    EXPECT_EQ(contents(files->instruments[0]), "later");

    const auto none = collector::save_instruments(directory, {}, at(13h));
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, collector::CollectorErrc::not_recordable);
    std::filesystem::remove_all(root);
}

TEST(InstrumentPagesTest, AListThatCannotBeNamedLeavesNoPartBehind) {
    const std::filesystem::path root = collector::test::temp_directory("collector_instruments_blocked");
    const std::filesystem::path directory = root / "SOLUSDT-LINEAR.BYBIT";
    const auto at = store::SavedAt(std::chrono::sys_days{std::chrono::year(2026) / 10 / 7}) + std::chrono::hours(9);
    // A directory, not empty, under the name the first page is to have.
    const std::filesystem::path blocked = directory / "instruments_20261007_0900_1.json";
    std::filesystem::create_directories(blocked);
    std::ofstream(blocked / "in the way") << "kept";

    const std::vector<std::string_view> pages{"one", "two"};
    const auto saved = collector::save_instruments(directory, pages, at);
    ASSERT_FALSE(saved);
    EXPECT_EQ(saved.error().errc, collector::CollectorErrc::write_failed);
    // Neither page under its name, nor a .part of either: only what was in the way.
    EXPECT_EQ(collector::test::file_names(directory), std::vector<std::string>{"instruments_20261007_0900_1.json"});
    EXPECT_TRUE(std::filesystem::exists(blocked / "in the way"));
    std::filesystem::remove_all(root);
}
