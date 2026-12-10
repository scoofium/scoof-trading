#pragma once

// What the simulation tests share: an instrument, and its market data at its precisions.

#include <chrono>
#include <cstdint>
#include <format>
#include <string_view>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::sim::test {
    inline constexpr std::string_view BTC_PERPETUAL = "BTCUSDT-LINEAR.BYBIT"; // prices at 0.1, sizes at 0.001; settles in USDT

    inline const Currency& usdt() {
        static const Currency currency = *Currency::from(8, "USDT");
        return currency;
    }

    inline InstrumentId btc() {
        return *InstrumentId::from(BTC_PERPETUAL);
    }

    inline InstrumentSpec btc_spec() {
        return *InstrumentSpec::from(btc(), Price(1, 1), Quantity(1, 3), Quantity(1, 3));
    }

    // Instruments holding BTC_PERPETUAL.
    inline Instruments instruments() {
        Instruments out;
        out.add(Instrument(*CryptoPerpetual::from(btc_spec(), *Currency::from(8, "BTC"), usdt(), usdt())));
        return out;
    }

    inline constexpr std::string_view BTC_SPOT = "BTCUSDT-SPOT.BYBIT"; // a pair: prices at 0.1, sizes at 0.000001 BTC

    // The coin BTC_SPOT buys, which its buys are charged their fees in.
    inline const Currency& btc_coin() {
        static const Currency currency = *Currency::from(8, "BTC");
        return currency;
    }

    inline InstrumentId btc_spot() {
        return *InstrumentId::from(BTC_SPOT);
    }

    // BTC_SPOT, of BTC against USDT.
    inline Instrument spot_pair() {
        const auto spec = *InstrumentSpec::from(btc_spot(), Price(1, 1), Quantity(1, 6), Quantity(1, 6));
        return Instrument(*CurrencyPair::from(spec, btc_coin(), usdt()));
    }

    // A quote of BTC_PERPETUAL at `bid` and `ask` tenths, of a thousandth each, at `at`.
    inline QuoteTick quote(const std::int64_t bid, const std::int64_t ask, const std::chrono::milliseconds at = std::chrono::milliseconds(0)) {
        return QuoteTick::from(btc(), scoof::Price(bid, 1), scoof::Price(ask, 1), scoof::Quantity(1000, 3), scoof::Quantity(1000, 3), at, at).value();
    }

    // A trade of BTC_PERPETUAL of `size` thousandths at `price` tenths, at `at`.
    inline TradeTick trade(const std::int64_t price, const std::uint64_t size = 1000, const std::chrono::milliseconds at = std::chrono::milliseconds(0)) {
        static std::uint64_t next = 0;
        return *TradeTick::from(btc(), Price(price, 1), Quantity(size, 3), AggressorSide::Buyer, std::format("t{}", ++next), at, at);
    }
}
