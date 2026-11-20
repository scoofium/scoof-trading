#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string>

#include "adapter/okx/protocol/Channels.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/Requests.h"

namespace okx = scoof::okx;
using namespace std::chrono_literals;

TEST(OkxRequestsTest, SubscribeListsTheChannelsAsObjects) {
    const std::array channels{
        okx::tickers_channel("BTC-USDT"),
        okx::book_channel(okx::BookDepth::Bbo, "BTC-USDT-SWAP"),
        okx::orders_channel(),
    };
    EXPECT_EQ(okx::subscribe(channels, "17"),
              R"({"id":"17","op":"subscribe","args":[{"channel":"tickers","instId":"BTC-USDT"},)"
              R"({"channel":"bbo-tbt","instId":"BTC-USDT-SWAP"},{"channel":"orders","instType":"ANY"}]})");
    EXPECT_EQ(okx::unsubscribe(std::array{okx::candle_channel("1m", "ETH-USDT")}),
              R"({"op":"unsubscribe","args":[{"channel":"candle1m","instId":"ETH-USDT"}]})");
}

TEST(OkxRequestsTest, ChannelsNameWhatTheyCover) {
    EXPECT_EQ(okx::trades_channel("BTC-USDT").channel, "trades");
    EXPECT_EQ(okx::trades_all_channel("BTC-USDT").channel, "trades-all");
    EXPECT_EQ(okx::book_channel(okx::BookDepth::Books5, "X").channel, "books5");
    EXPECT_EQ(okx::book_channel(okx::BookDepth::BooksL2Tbt, "X").channel, "books-l2-tbt");
    EXPECT_EQ(okx::positions_channel(okx::InstType::Swap).inst_type, "SWAP");
    EXPECT_EQ(okx::account_channel().channel, "account");
}

TEST(OkxRequestsTest, LoginIsSignedAsOkxDocuments) {
    // HMAC-SHA256 of "1538054050GET/users/self/verify" under "secret", in base64.
    EXPECT_EQ(okx::login_signature("secret", 1538054050s), "Gj2hQIVKFcXbiwCak8SmVOu5mxPCizWDdmUAhbx8Z+s=");
    EXPECT_EQ(okx::login("key", "secret", "pass phrase", 1538054050s),
              R"({"op":"login","args":[{"apiKey":"key","passphrase":"pass phrase","timestamp":"1538054050",)"
              R"("sign":"Gj2hQIVKFcXbiwCak8SmVOu5mxPCizWDdmUAhbx8Z+s="}]})");
    EXPECT_EQ(okx::PING, "ping");
}

TEST(OkxEndpointsTest, InstrumentsTargetNamesTheType) {
    EXPECT_EQ(okx::instruments_target(okx::InstType::Swap), "/api/v5/public/instruments?instType=SWAP");
    EXPECT_EQ(okx::instruments_target(okx::InstType::Spot), "/api/v5/public/instruments?instType=SPOT");
}

TEST(OkxEndpointsTest, HistoryTargetsTakeWhatIsGiven) {
    EXPECT_EQ(okx::candles_target("BTC-USDT", "1m"), "/api/v5/market/candles?instId=BTC-USDT&bar=1m");
    EXPECT_EQ(okx::candles_target("BTC-USDT", "1H", 2000ms, 1000ms, 300), "/api/v5/market/candles?instId=BTC-USDT&bar=1H&after=2000&before=1000&limit=300");
    EXPECT_EQ(okx::history_candles_target("BTC-USDT-SWAP", "1Dutc", 5ms, std::nullopt, 100),
              "/api/v5/market/history-candles?instId=BTC-USDT-SWAP&bar=1Dutc&after=5&limit=100");
    EXPECT_EQ(okx::trades_target("BTC-USDT"), "/api/v5/market/trades?instId=BTC-USDT");
    EXPECT_EQ(okx::trades_target("BTC-USDT", 500), "/api/v5/market/trades?instId=BTC-USDT&limit=500");
}

TEST(OkxEndpointsTest, BillsTargetPagesByBillId) {
    EXPECT_EQ(okx::bills_target(okx::InstType::Swap, okx::FUNDING_BILL_TYPE), "/api/v5/account/bills?instType=SWAP&type=8");
    EXPECT_EQ(okx::bills_target(okx::InstType::Swap, okx::FUNDING_BILL_TYPE, 1000ms, "623950854533513219", 100),
              "/api/v5/account/bills?instType=SWAP&type=8&begin=1000&after=623950854533513219&limit=100");
}
