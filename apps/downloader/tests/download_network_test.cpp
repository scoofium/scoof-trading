// Against the real exchanges: two days of a venue's bars fetched into their files, read back by
// Arrow, so as to see what offline tests can only assume: that a venue's own idea of what opens
// on a day leaves neither a gap nor an overlap between one day's file and the next's.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <arrow/api.h>
#include <arrow/io/file.h>
#include <parquet/arrow/reader.h>

#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/instrument/InstrumentLoadError.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/feed/MarketFeed.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "adapter/okx/instrument/InstrumentLoadError.h"
#include "connect/https/HttpsClient.h"
#include "downloader/Download.h"
#include "downloader/DownloadConfig.h"
#include "downloader/DownloaderOptions.h"
#include "downloader/DownloadLog.h"
#include "downloader/DownloadPlan.h"
#include "downloader/PacedFetch.h"
#include "io/IOContext.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/Instruments.h"
#include "protocol/bybit/Endpoints.h"
#include "protocol/bybit/enums/Category.h"
#include "protocol/okx/Endpoints.h"

namespace {
    using namespace std::chrono;
    using namespace scoof;
    using downloader::DownloaderOptions;

    // Days long past, whose bars do not change, and a day after them taken for today, so that
    // the test asks for the same days whenever it runs.
    constexpr sys_days FIRST = 2026y / October / 1d;
    constexpr sys_days SECOND = 2026y / October / 2d;
    constexpr sys_days TODAY = 2026y / November / 1d;

    constexpr std::int64_t MINUTE_MS = 60'000;

    std::int64_t ms_of(const sys_days day) {
        return duration_cast<milliseconds>(day.time_since_epoch()).count();
    }

    template<typename T>
    T check(arrow::Result<T> result) {
        EXPECT_TRUE(result.ok()) << result.status().ToString();
        return std::move(result).ValueOrDie();
    }

    std::shared_ptr<arrow::Table> table_of(const std::filesystem::path& path) {
        const auto file = check(arrow::io::ReadableFile::Open(path.string()));
        const auto reader = check(parquet::arrow::OpenFile(file, arrow::default_memory_pool()));
        return check(reader->ReadTable());
    }

    // The times in `column` of a file's rows, in milliseconds since the epoch.
    std::vector<std::int64_t> times_of(const arrow::Table& table, const std::string& column) {
        std::vector<std::int64_t> out;
        for (const auto& chunk: table.GetColumnByName(column)->chunks()) {
            const auto array = std::static_pointer_cast<arrow::TimestampArray>(chunk);
            for (std::int64_t row = 0; row < array->length(); ++row) {
                out.push_back(array->Value(row));
            }
        }
        return out;
    }

    std::int32_t scale_of(const arrow::Table& table, const std::string& column) {
        return static_cast<const arrow::Decimal128Type&>(*table.schema()->GetFieldByName(column)->type()).scale();
    }

    class DownloadNetworkTest: public testing::Test {
    protected:
        void SetUp() override {
            root = std::filesystem::temp_directory_path() / std::format("scoof_download_network_{}", testing::UnitTest::GetInstance()->current_test_info()->name());
            std::filesystem::remove_all(root);
        }

        void TearDown() override {
            std::filesystem::remove_all(root);
        }

        // Options for the two days, of a minute's bars, as they page the most.
        [[nodiscard]]
        DownloaderOptions two_days() const {
            DownloaderOptions options;
            options.from = FIRST;
            options.to = SECOND;
            options.out = root;
            return options;
        }

        // Runs what `feed` fetches of `instrument`, and sees that the two files hold each minute
        // of the two days once, with the columns at the instrument's precisions.
        template<typename Feed>
        void downloads_every_minute(const io::IOContext& context, Feed& feed, const Instruments& instruments, const std::string_view instrument) {
            const downloader::DownloadLog log{
                .info = [](const std::string_view) {},
                .error = [](const std::string_view line) { ADD_FAILURE() << line; },
            };
            const auto plan = downloader::plan_download(two_days(), instrument, TODAY);
            ASSERT_TRUE(plan) << plan.error().detail;
            ASSERT_EQ(plan->days.size(), 2u);

            const auto result = downloader::run_download(context, feed, instruments, *plan, downloader::DownloadConfig{}, log);
            ASSERT_TRUE(result.complete());
            ASSERT_EQ(result.fetched, 2u);

            // Each bar closes a minute after the one before, across the end of the first day too,
            // from the close of the first day's first minute to the end of the second day.
            std::vector<std::int64_t> closes;
            for (const auto& day: plan->days) {
                const auto table = table_of(day.file);
                const auto file_closes = times_of(*table, "ts_venue");
                EXPECT_EQ(times_of(*table, "ts_local"), file_closes);
                closes.insert(closes.end(), file_closes.begin(), file_closes.end());

                const auto& spec = spec_of(*instruments.find(instrument));
                EXPECT_EQ(scale_of(*table, "open"), spec.price_precision());
                EXPECT_EQ(scale_of(*table, "volume"), spec.size_precision());
            }
            ASSERT_EQ(closes.size(), 2u * 1440u);
            EXPECT_EQ(closes.front(), ms_of(FIRST) + MINUTE_MS);
            EXPECT_EQ(closes.back(), ms_of(SECOND + days(1)));
            for (std::size_t i = 1; i < closes.size(); ++i) {
                ASSERT_EQ(closes[i] - closes[i - 1], MINUTE_MS) << "at bar " << i;
            }
        }

        std::filesystem::path root;
    };
}

TEST_F(DownloadNetworkTest, BybitsBarsOfTwoDaysMeetAtTheirEnd) {
    const io::IOContext context;
    auto http = https::HttpsClient::create(context, {.host = std::string(bybit::MAINNET_REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    Instruments instruments;
    Currencies currencies;
    const downloader::DownloadLog silent;
    adapter::bybit::MarketFeed feed(context, downloader::paced_fetch(context, adapter::fetch_with(*http), 100ms), instruments, currencies, {.categories = {bybit::Category::Linear}},
                                    downloader::download_callbacks<adapter::bybit::InstrumentLoadError>(silent));
    downloads_every_minute(context, feed, instruments, "BTCUSDT-LINEAR.BYBIT");
}

TEST_F(DownloadNetworkTest, OkxsBarsOfTwoDaysMeetAtTheirEnd) {
    const io::IOContext context;
    auto http = https::HttpsClient::create(context, {.host = std::string(okx::REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    Instruments instruments;
    Currencies currencies;
    adapter::okx::ContractSizes sizes;
    const downloader::DownloadLog silent;
    adapter::okx::MarketFeed feed(context, downloader::paced_fetch(context, adapter::fetch_with(*http), 100ms), instruments, currencies, sizes, {},
                                  downloader::download_callbacks<adapter::okx::InstrumentLoadError>(silent));
    downloads_every_minute(context, feed, instruments, "BTC-USDT-SWAP.OKX");
}
