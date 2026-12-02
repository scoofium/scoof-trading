#pragma once

#include <string_view>

namespace scoof::adapter::test {
    // Binance's exchangeInfo, as the adapter's tests load it: the perpetual BTCUSDT, prices at
    // 0.10 and sizes at 0.001; the quarterly future BTCUSDT_261225, delivered at the end of
    // 2026; and a perpetual already delisted.
    inline constexpr std::string_view BINANCE_EXCHANGE_INFO = R"({"timezone":"UTC","serverTime":1796203882979,"symbols":[
        {"symbol":"BTCUSDT","pair":"BTCUSDT","contractType":"PERPETUAL","deliveryDate":4133404800000,"onboardDate":1567965300000,
         "status":"TRADING","baseAsset":"BTC","quoteAsset":"USDT","marginAsset":"USDT","underlyingType":"COIN",
         "filters":[{"filterType":"PRICE_FILTER","minPrice":"556.80","maxPrice":"4529764","tickSize":"0.10"},
                    {"filterType":"LOT_SIZE","minQty":"0.001","maxQty":"1000","stepSize":"0.001"},
                    {"filterType":"MARKET_LOT_SIZE","minQty":"0.001","maxQty":"120","stepSize":"0.001"},
                    {"filterType":"MIN_NOTIONAL","notional":"100"}]},
        {"symbol":"BTCUSDT_261225","pair":"BTCUSDT","contractType":"CURRENT_QUARTER","deliveryDate":1798185600000,
         "onboardDate":1790409600000,"status":"TRADING","baseAsset":"BTC","quoteAsset":"USDT","marginAsset":"USDT",
         "underlyingType":"COIN",
         "filters":[{"filterType":"PRICE_FILTER","minPrice":"576.30","maxPrice":"1000000","tickSize":"0.10"},
                    {"filterType":"LOT_SIZE","minQty":"0.001","maxQty":"500","stepSize":"0.001"},
                    {"filterType":"MIN_NOTIONAL","notional":"5"}]},
        {"symbol":"GONEUSDT","pair":"GONEUSDT","contractType":"PERPETUAL","deliveryDate":1790409600000,"onboardDate":1,
         "status":"SETTLING","baseAsset":"GONE","quoteAsset":"USDT","marginAsset":"USDT","underlyingType":"COIN",
         "filters":[{"filterType":"PRICE_FILTER","minPrice":"0.0001","maxPrice":"100","tickSize":"0.0001"},
                    {"filterType":"LOT_SIZE","minQty":"1","maxQty":"1000000","stepSize":"1"}]}]})";
}
