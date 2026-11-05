#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <optional>
#include <vector>

#include "model/funding/FundingRate.h"
#include "store/reader/FundingReader.h"
#include "support/parquet_files.h"

namespace {
    using scoof::FundingRate;
    using scoof::InstrumentId;
    using scoof::store::FundingColumns;
    using scoof::store::FundingReader;
    using scoof::store::StoreErrc;
    using scoof::store::test::int64s;
    using scoof::store::test::strings;
    using scoof::store::test::temp_path;
    using scoof::store::test::write_parquet;
    using namespace std::chrono_literals;

    const InstrumentId SOL = *InstrumentId::from("SOLUSDT-PERP.BINANCE");

    // Rates of SOL at the default precision of 8, mark prices at 2.
    FundingColumns sol_funding() {
        FundingColumns columns;
        columns.instrument.id = SOL;
        // As Binance gives them: the rate in "funding_rate", no ts_local, no funding time apart.
        columns.time.ts_local.reset();
        columns.rate = "funding_rate";
        columns.funding_time.reset();
        columns.price_precision = 2;
        return columns;
    }

    class FundingReaderTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove(path);
        }

        // Every rate of the file at `path`, and the reader, for how it ended.
        std::pair<std::vector<FundingRate>, std::optional<scoof::store::StoreError>> read(const FundingColumns& columns) {
            auto reader = FundingReader::open(path, columns);
            EXPECT_TRUE(reader) << reader.error().detail;
            std::vector<FundingRate> rates;
            if (!reader) {
                return {rates, reader.error()};
            }
            while (auto rate = reader->next()) {
                rates.push_back(std::move(*rate));
            }
            EXPECT_EQ(reader->count(), rates.size());
            return {rates, reader->error()};
        }

        std::filesystem::path path = temp_path("libstore_funding_reader");
    };
}

TEST_F(FundingReaderTest, AHistoryOfRatesChargedIsReadAsSettledRates) {
    // As Binance's fundingRate gives them: older rates have an empty mark price.
    write_parquet(path, {
        {"funding_time", int64s({0, 28'800'000, 57'600'000})},
        {"funding_rate", strings({"0.00010000", "-0.00002500", "0.00005000"})},
        {"mark_price", strings({"", std::nullopt, "142.37"})},
    });
    auto columns = sol_funding();
    columns.time.ts_venue = "funding_time";

    const auto [rates, error] = read(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(rates.size(), 3u);
    EXPECT_EQ(rates[0].instrument_id(), SOL);
    EXPECT_EQ(rates[0].rate().raw(), 10000);
    EXPECT_EQ(rates[0].rate().precision(), 8);
    EXPECT_EQ(rates[0].funding_time(), 0ms);
    EXPECT_TRUE(rates[0].is_settled());
    EXPECT_FALSE(rates[0].mark_price());
    EXPECT_EQ(rates[1].rate().raw(), -2500);
    EXPECT_FALSE(rates[1].mark_price());
    EXPECT_EQ(rates[2].funding_time(), 57'600'000ms);
    ASSERT_TRUE(rates[2].mark_price());
    EXPECT_EQ(rates[2].mark_price()->raw(), 14237);
}

TEST_F(FundingReaderTest, ForecastsHaveAFundingTimeOfTheirOwn) {
    write_parquet(path, {
        {"ts_venue", int64s({1000, 2000})},
        {"funding_rate", strings({"0.0001", "0.00012"})},
        {"next_funding_time", int64s({28'800'000, 28'800'000})},
    });
    auto columns = sol_funding();
    columns.funding_time = "next_funding_time";
    columns.mark_price.reset();

    const auto [rates, error] = read(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(rates.size(), 2u);
    EXPECT_EQ(rates[0].ts_venue(), 1000ms);
    EXPECT_EQ(rates[0].funding_time(), 28'800'000ms);
    EXPECT_FALSE(rates[0].is_settled());
    EXPECT_EQ(rates[1].rate().raw(), 12000);
}

TEST_F(FundingReaderTest, ABadRateStopsTheReadingAndSaysWhy) {
    write_parquet(path, {
        {"ts_venue", int64s({1000, 2000})},
        {"funding_rate", strings({"0.0001", "lots"})},
    });
    auto columns = sol_funding();
    columns.mark_price.reset();

    const auto [rates, error] = read(columns);

    EXPECT_EQ(rates.size(), 1u);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->errc, StoreErrc::invalid_value);
}

TEST_F(FundingReaderTest, AMissingRateColumnFailsTheOpening) {
    write_parquet(path, {
        {"ts_venue", int64s({1000})},
        {"rate", strings({"0.0001"})},
    });
    const auto reader = FundingReader::open(path, sol_funding());
    ASSERT_FALSE(reader);
    EXPECT_EQ(reader.error().errc, StoreErrc::missing_column);
}
