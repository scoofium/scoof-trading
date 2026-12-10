// Tests for BacktestDataClient: the history requests of a backtest's strategies answered from
// what was replayed so far, as the data engine's default client; and for the sources of data held
// in memory or read by a reader.

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "engine/data/DataEngine.h"
#include "engine/data/DataType.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/data/BacktestDataClient.h"
#include "sim/data/DataSource.h"
#include "sim/data/ReaderSource.h"
#include "sim/data/VectorSource.h"
#include "support/sim_test_support.h"
#include "tools/str/CString.h"

namespace {
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::sim::test::BTC_PERPETUAL;
    using scoof::sim::test::quote;
    using scoof::sim::test::trade;
    using namespace std::chrono_literals;

    using Engine = scoof::DataEngine<QuoteTick, TradeTick>;
    using Client = scoof::sim::BacktestDataClient<QuoteTick, TradeTick>;
    using Data = Client::Data;

    // A data engine whose default client is a BacktestDataClient keeping `keep` of each.
    class BacktestDataClientTest: public testing::Test {
    protected:
        void keeping(const std::size_t keep) {
            auto made = std::make_unique<Client>(keep);
            client = made.get();
            ASSERT_TRUE(engine.register_client(std::move(made)));
            ASSERT_TRUE(engine.set_default_client(Client::ID));
        }

        // The times of the trades of BTC_PERPETUAL a request of `start`, `end` and `limit` is
        // answered with, in seconds; nothing if it is not answered at once.
        std::optional<std::vector<std::int64_t>> trades(const std::optional<std::chrono::milliseconds> start = std::nullopt,
                                                        const std::optional<std::chrono::milliseconds> end = std::nullopt,
                                                        const std::optional<std::size_t> limit = std::nullopt) {
            std::optional<std::vector<std::int64_t>> answered;
            const auto asked = engine.request({.type = scoof::DataType<QuoteTick, TradeTick>::of<TradeTick>(),
                                               .key = scoof::CString<>(BTC_PERPETUAL),
                                               .start = start,
                                               .end = end,
                                               .limit = limit},
                                              [&](Engine::RequestId, const std::span<const Data> data) {
                                                  answered.emplace();
                                                  for (const Data& item: data) {
                                                      answered->push_back(std::chrono::duration_cast<std::chrono::seconds>(scoof::sim::time_of(item).since_epoch()).count());
                                                  }
                                              });
            EXPECT_TRUE(asked);
            return answered;
        }

        // Records a trade at `at`, and a quote at the same time, which no trade request answers with.
        void replay(const std::chrono::milliseconds at) {
            static_cast<void>(client->record(Data(trade(650000, 1000, at)))); // given back, which the backtest publishes
            static_cast<void>(client->record(Data(quote(650000, 650005, at))));
        }

        Engine::Bus bus;
        Engine engine{bus};
        Client* client = nullptr;
    };
}

TEST_F(BacktestDataClientTest, AnswersWithWhatWasReplayedWithinTheRequestsBounds) {
    keeping(10);
    for (const auto at: {1s, 2s, 3s, 4s}) {
        replay(at);
    }
    EXPECT_EQ(trades(), (std::vector<std::int64_t>{1, 2, 3, 4}));
    EXPECT_EQ(trades(2s, 3s), (std::vector<std::int64_t>{2, 3})); // both ends included
    EXPECT_EQ(trades(std::nullopt, std::nullopt, 3), (std::vector<std::int64_t>{2, 3, 4})); // the newest, oldest first
    EXPECT_EQ(trades(std::nullopt, 2s, 5), (std::vector<std::int64_t>{1, 2}));
    EXPECT_EQ(trades(5s), std::vector<std::int64_t>{}); // answered, with nothing
}

TEST_F(BacktestDataClientTest, KeepsTheNewestOfEachTypeAndKeyAndForgetsThemOnReset) {
    keeping(2);
    for (const auto at: {1s, 2s, 3s}) {
        replay(at);
    }
    EXPECT_EQ(trades(), (std::vector<std::int64_t>{2, 3}));

    client->reset();
    EXPECT_EQ(trades(), std::vector<std::int64_t>{});
}

TEST_F(BacktestDataClientTest, KeepingNoneGivesTheItemBackUntouched) {
    keeping(0);
    Data item(trade(650000, 1000, 1s));
    const Data& given = client->record(std::move(item));
    EXPECT_EQ(&given, &item); // not taken over: there is nowhere to keep it
    EXPECT_EQ(std::get<TradeTick>(given).ts_venue().since_epoch(), 1s);
    EXPECT_EQ(trades(), std::vector<std::int64_t>{});
}

TEST(VectorSourceTest, GivesItsItemsInTimeOrderThoseOfOneTimeAsGiven) {
    scoof::sim::VectorSource<QuoteTick, TradeTick> source({trade(1, 1000, 2s), quote(650000, 650005, 1s), trade(2, 1000, 2s), quote(650000, 650005, 0s)});
    std::vector<std::string> given;
    while (const auto item = source.next()) {
        const auto at = std::chrono::duration_cast<std::chrono::seconds>(scoof::sim::time_of(*item).since_epoch()).count();
        given.push_back(std::holds_alternative<TradeTick>(*item) ? std::format("trade {} at {}", std::get<TradeTick>(*item).price().raw(), at)
                                                                 : std::format("quote at {}", at));
    }
    EXPECT_EQ(given, (std::vector<std::string>{"quote at 0", "quote at 1", "trade 1 at 2", "trade 2 at 2"}));
    EXPECT_FALSE(source.next()); // and nothing ever after
}

namespace {
    // Gives `count` trades a second apart, then nothing.
    struct CountingReader final {
        int count = 0;
        int given = 0;

        std::optional<TradeTick> next() {
            if (given == count) {
                return std::nullopt;
            }
            ++given;
            return trade(650000, 1000, std::chrono::seconds(given));
        }
    };
}

TEST(ReaderSourceTest, GivesWhatItsReaderReadsAndKeepsTheReader) {
    scoof::sim::ReaderSource<CountingReader, QuoteTick, TradeTick> source(CountingReader{.count = 2});
    ASSERT_TRUE(source.next());
    const auto second = source.next();
    ASSERT_TRUE(second);
    EXPECT_EQ(std::get<TradeTick>(*second).ts_venue().since_epoch(), 2s);
    EXPECT_FALSE(source.next());
    EXPECT_EQ(source.reader().given, 2);
}
