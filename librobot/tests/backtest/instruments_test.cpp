// Tests for the instrument a backtest trades: made of its options, or read from a venue's
// saved instrument lists by the venue's reader.

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <variant>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/instrument/Instruments.h"
#include "robot/backtest/BacktestOptions.h"
#include "robot/backtest/BacktestRunner.h"
#include "robot/backtest/BacktestVenue.h"
#include "robot/backtest/InstrumentsErrc.h"
#include "robot/backtest/InstrumentsError.h"

namespace {
    using scoof::InstrumentId;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::robot::BacktestOptions;
    using scoof::robot::InstrumentsErrc;
    using scoof::robot::InstrumentsError;

    InstrumentId id(const std::string_view text) {
        return *InstrumentId::from(text);
    }

    // A venue whose saved response is an instrument id a line, each a perpetual at tenths and
    // thousandths; "garbage" is not one of its responses.
    [[nodiscard]]
    std::expected<void, InstrumentsError> read_lines(const InstrumentId&, const std::span<const std::string_view> responses, scoof::Instruments& instruments) {
        const auto usdt = *scoof::Currency::from(8, "USDT");
        for (const std::string_view response: responses) {
            if (response == "garbage") {
                return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_response, "not an instrument list"});
            }
            const auto spec = *scoof::InstrumentSpec::from(id(response), Price(1, 1), Quantity(1, 3), Quantity(1, 3));
            instruments.add(scoof::Instrument(*scoof::CryptoPerpetual::from(spec, *scoof::Currency::from(8, "BTC"), usdt, usdt)));
        }
        return {};
    }

    const std::array VENUES{scoof::robot::BacktestVenue{.venue = "BYBIT", .read = read_lines}};
}

TEST(BacktestInstrumentsTest, TheInstrumentMadeIsAPerpetualOfTheOptions) {
    const auto instruments = scoof::robot::backtest_instruments(id("SOLUSDT-PERP.BINANCE"), {});
    ASSERT_TRUE(instruments) << instruments.error().detail;
    const scoof::Instrument* instrument = instruments->find("SOLUSDT-PERP.BINANCE");
    ASSERT_NE(instrument, nullptr);
    EXPECT_EQ(scoof::spec_of(*instrument).price_precision(), 2);
    EXPECT_EQ(scoof::spec_of(*instrument).size_precision(), 3);
    const auto* perpetual = std::get_if<scoof::CryptoPerpetual>(instrument);
    ASSERT_NE(perpetual, nullptr);
    EXPECT_EQ(perpetual->base_currency().symbol(), "SOL");
    EXPECT_EQ(perpetual->settlement_currency().symbol(), "USDT");

    // A symbol that does not hold the quote currency needs its base given.
    BacktestOptions euro;
    euro.quote = "EUR";
    EXPECT_EQ(scoof::robot::backtest_instruments(id("SOLUSDT-PERP.BINANCE"), euro).error().errc, InstrumentsErrc::invalid_currency);
    euro.base = "SOL";
    EXPECT_TRUE(scoof::robot::backtest_instruments(id("SOLUSDT-PERP.BINANCE"), euro));

    BacktestOptions fine;
    fine.price_precision = 12;
    EXPECT_EQ(scoof::robot::backtest_instruments(id("SOLUSDT-PERP.BINANCE"), fine).error().errc, InstrumentsErrc::invalid_precision);
}

TEST(BacktestInstrumentsTest, SavedInstrumentsAreReadByTheInstrumentsVenue) {
    const std::array<std::string_view, 2> responses{"ETHUSDT-LINEAR.BYBIT", "BTCUSDT-LINEAR.BYBIT"};
    const auto instruments = scoof::robot::saved_instruments(id("BTCUSDT-LINEAR.BYBIT"), responses, VENUES);
    ASSERT_TRUE(instruments) << instruments.error().detail;
    const scoof::Instrument* instrument = instruments->find("BTCUSDT-LINEAR.BYBIT");
    ASSERT_NE(instrument, nullptr);
    EXPECT_EQ(scoof::spec_of(*instrument).price_precision(), 1); // the venue's, not the options'
}

TEST(BacktestInstrumentsTest, SavedInstrumentsThatCannotBeUsedAreSaid) {
    const std::array<std::string_view, 1> other{"ETHUSDT-LINEAR.BYBIT"};
    const auto missing = scoof::robot::saved_instruments(id("BTCUSDT-LINEAR.BYBIT"), other, VENUES);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().errc, InstrumentsErrc::not_listed);
    EXPECT_NE(missing.error().detail.find("BTCUSDT-LINEAR.BYBIT is not among the saved instruments of BYBIT"), std::string::npos);

    const std::array<std::string_view, 1> garbage{"garbage"};
    const auto unread = scoof::robot::saved_instruments(id("BTCUSDT-LINEAR.BYBIT"), garbage, VENUES);
    ASSERT_FALSE(unread);
    EXPECT_EQ(unread.error().errc, InstrumentsErrc::invalid_response);
    EXPECT_EQ(unread.error().detail, "the saved instruments of BYBIT: not an instrument list");

    // A venue this list of venues does not read.
    EXPECT_EQ(scoof::robot::saved_instruments(id("SOLUSDT-PERP.BINANCE"), other, VENUES).error().errc, InstrumentsErrc::unknown_venue);
}

TEST(InstrumentsErrcTest, NamesEachError) {
    EXPECT_EQ(to_string(InstrumentsErrc::unknown_venue), "unknown venue");
    EXPECT_EQ(to_string(InstrumentsErrc::not_listed), "not listed");
}
