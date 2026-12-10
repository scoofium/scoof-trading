#pragma once

// OKX's answers, as its V5 API sends them, for the adapter's tests.

#include <string_view>

namespace scoof::adapter::okx::test {
    // BTC-USDT: prices at 0.1, sizes at 0.00000001.
    inline constexpr std::string_view SPOT_INSTRUMENTS = R"({"code":"0","msg":"","data":[
        {"baseCcy":"BTC","ctMult":"","ctType":"","ctVal":"","ctValCcy":"","expTime":"","instFamily":"","instId":"BTC-USDT",
         "instType":"SPOT","lever":"10","listTime":"1606468572000","lotSz":"0.00000001","maxLmtSz":"9999999999","maxMktSz":"1000000",
         "minSz":"0.00001","optType":"","quoteCcy":"USDT","settleCcy":"","state":"live","stk":"","tickSz":"0.1","uly":""},
        {"baseCcy":"TST","ctMult":"","ctType":"","ctVal":"","ctValCcy":"","expTime":"","instFamily":"","instId":"TST-USDT",
         "instType":"SPOT","lever":"","listTime":"1606468572000","lotSz":"1","maxLmtSz":"10","maxMktSz":"10",
         "minSz":"1","optType":"","quoteCcy":"USDT","settleCcy":"","state":"test","stk":"","tickSz":"0.1","uly":""}]})";

    // BTC-USDT-SWAP, linear, a contract 0.01 BTC: prices at 0.1, sizes at 0.1 contracts, so
    // 0.001 BTC. BTC-USD-SWAP, inverse, a contract 100 USD, which the model has not.
    inline constexpr std::string_view SWAP_INSTRUMENTS = R"({"code":"0","msg":"","data":[
        {"alias":"","baseCcy":"","category":"1","ctMult":"1","ctType":"linear","ctVal":"0.01","ctValCcy":"BTC","expTime":"",
         "instFamily":"BTC-USDT","instId":"BTC-USDT-SWAP","instType":"SWAP","lever":"100","listTime":"1573557408000","lotSz":"0.1",
         "maxLmtSz":"100000000","maxMktSz":"12000","minSz":"0.1","optType":"","quoteCcy":"","settleCcy":"USDT","state":"live",
         "stk":"","tickSz":"0.1","uly":"BTC-USDT"},
        {"alias":"","baseCcy":"","category":"1","ctMult":"1","ctType":"inverse","ctVal":"100","ctValCcy":"USD","expTime":"",
         "instFamily":"BTC-USD","instId":"BTC-USD-SWAP","instType":"SWAP","lever":"100","listTime":"1573557408000","lotSz":"1",
         "maxLmtSz":"1000000","maxMktSz":"5000","minSz":"1","optType":"","quoteCcy":"","settleCcy":"BTC","state":"live",
         "stk":"","tickSz":"0.1","uly":"BTC-USD"}]})";

    // BTC-USDT-250328, a linear future like the swap, which the model does not take.
    inline constexpr std::string_view FUTURES_INSTRUMENTS = R"({"code":"0","msg":"","data":[
        {"alias":"quarter","baseCcy":"","category":"1","ctMult":"1","ctType":"linear","ctVal":"0.01","ctValCcy":"BTC",
         "expTime":"1743148800000","instFamily":"BTC-USDT","instId":"BTC-USDT-250328","instType":"FUTURES","lever":"100",
         "listTime":"1727424000000","lotSz":"0.1","maxLmtSz":"100000000","maxMktSz":"12000","minSz":"0.1","optType":"",
         "quoteCcy":"","settleCcy":"USDT","state":"live","stk":"","tickSz":"0.1","uly":"BTC-USDT"}]})";

    inline constexpr std::string_view OPTION_INSTRUMENTS = R"({"code":"0","msg":"","data":[
        {"baseCcy":"","ctMult":"0.1","ctType":"","ctVal":"1","ctValCcy":"BTC","expTime":"1703836800000","instFamily":"BTC-USD",
         "instId":"BTC-USD-231229-80000-C","instType":"OPTION","lever":"","listTime":"1688630400000","lotSz":"1","minSz":"1",
         "optType":"C","quoteCcy":"","settleCcy":"BTC","state":"live","stk":"80000","tickSz":"0.0005","uly":"BTC-USD"}]})";
}
