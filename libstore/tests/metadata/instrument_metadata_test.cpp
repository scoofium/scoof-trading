#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/CryptoFuture.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/TradeTick.h"
#include "store/StoreErrc.h"
#include "store/metadata/FileMetadata.h"
#include "store/metadata/InstrumentMetadata.h"
#include "store/writer/InstrumentOptions.h"
#include "store/writer/ParquetWriter.h"
#include "support/parquet_files.h"

namespace {
    using namespace scoof;
    using namespace std::chrono_literals;
    using store::FileMetadata;
    using store::StoreErrc;

    const Currency BTC = *Currency::from(8, "BTC");
    const Currency USDT = *Currency::from(6, "USDT");

    // A pair of every limit, its maximum finer than its step, as Bybit gives a spot's.
    Instrument pair() {
        const auto spec = InstrumentSpec::from(*InstrumentId::from("BTCUSDT-SPOT.BYBIT"), Price<>(1, 2), Quantity<>(1, 6), Quantity<>(48, 6), Quantity<>(7173956243, 8),
                                               Money<>(5, 0), Quantity<>(150, 0));
        return *CurrencyPair::from(*spec, BTC, USDT);
    }

    // A perpetual of no limits but its minimum, sized in contracts of 0.01 BTC, as OKX's are.
    Instrument perpetual() {
        const auto spec = InstrumentSpec::from(*InstrumentId::from("BTC-USDT-SWAP.OKX"), Price<>(10, 2), Quantity<>(1, 2), Quantity<>(1, 2));
        return *CryptoPerpetual::from(*spec, BTC, USDT, USDT, Quantity<>(1, 2));
    }

    Instrument future() {
        const auto spec = InstrumentSpec::from(*InstrumentId::from("BTCUSDT-27MAR27.BYBIT"), Price<>(5, 1), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(1000, 0));
        return *CryptoFuture::from(*spec, BTC, USDT, USDT, VenueTime(1'790'000'000'000ms), VenueTime(1'806'134'400'000ms));
    }

    // `metadata` with `key`'s value replaced, or the key left out where `value` is none.
    FileMetadata with(FileMetadata metadata, const std::string& key, const std::optional<std::string>& value) {
        std::erase_if(metadata, [&](const auto& pair) { return pair.first == key && !value; });
        for (auto& [name, text]: metadata) {
            if (name == key) {
                text = *value;
            }
        }
        return metadata;
    }

    // Why `metadata` is no instrument.
    std::string refused(const FileMetadata& metadata) {
        const auto instrument = store::instrument_from_metadata(metadata);
        EXPECT_FALSE(instrument);
        if (instrument) {
            return {};
        }
        EXPECT_EQ(instrument.error().errc, StoreErrc::invalid_value);
        return instrument.error().detail;
    }
}

TEST(InstrumentMetadataTest, EveryKindReadsBackAsItWas) {
    for (const Instrument& instrument: {pair(), perpetual(), future()}) {
        const auto read = store::instrument_from_metadata(store::instrument_metadata(instrument));
        ASSERT_TRUE(read) << read.error().detail;
        ASSERT_TRUE(*read);
        EXPECT_EQ(**read, instrument) << spec_of(instrument).id().value();
    }
}

TEST(InstrumentMetadataTest, ItsKeysAreAsTheyAreDocumented) {
    const FileMetadata metadata = store::instrument_metadata(pair());
    const auto value = [&](const std::string_view key) { return store::metadata_value(metadata, std::string("scoof.instrument.") + std::string(key)); };

    EXPECT_EQ(value("version"), "1");
    EXPECT_EQ(value("kind"), "pair");
    EXPECT_EQ(value("id"), "BTCUSDT-SPOT.BYBIT");
    // Every digit of its precision kept, as "0.01" is of 2, so that it reads back at it.
    EXPECT_EQ(value("price_increment"), "0.01");
    EXPECT_EQ(value("size_increment"), "0.000001");
    EXPECT_EQ(value("min_quantity"), "0.000048");
    EXPECT_EQ(value("max_quantity"), "71.73956243");
    EXPECT_EQ(value("max_market_quantity"), "150");
    EXPECT_EQ(value("min_notional"), "5");
    EXPECT_EQ(value("base_currency"), "BTC");
    EXPECT_EQ(value("base_currency_precision"), "8");
    EXPECT_EQ(value("quote_currency_precision"), "6");
    // Of a pair, nothing of a contract.
    EXPECT_FALSE(value("settlement_currency"));
    EXPECT_FALSE(value("contract_size"));

    // Of a perpetual, its contract and none of the limits it has not; of a future, its dates.
    const FileMetadata swap = store::instrument_metadata(perpetual());
    EXPECT_EQ(store::metadata_value(swap, "scoof.instrument.contract_size"), "0.01");
    EXPECT_EQ(store::metadata_value(swap, "scoof.instrument.price_increment"), "0.10");
    EXPECT_FALSE(store::metadata_value(swap, "scoof.instrument.max_quantity"));
    EXPECT_FALSE(store::metadata_value(swap, "scoof.instrument.activation"));
    const FileMetadata dated = store::instrument_metadata(future());
    EXPECT_EQ(store::metadata_value(dated, "scoof.instrument.kind"), "future");
    EXPECT_EQ(store::metadata_value(dated, "scoof.instrument.expiration"), "1806134400000");
}

TEST(InstrumentMetadataTest, NoInstrumentsKeysIsNoInstrument) {
    const auto none = store::instrument_from_metadata({});
    ASSERT_TRUE(none);
    EXPECT_FALSE(*none);
    // Of other keys, such as Arrow's, neither.
    const auto others = store::instrument_from_metadata({{"ARROW:schema", "..."}, {"writer", "pandas"}});
    ASSERT_TRUE(others);
    EXPECT_FALSE(*others);
}

TEST(InstrumentMetadataTest, WhatIsNotAsWrittenIsRefusedByItsKey) {
    const FileMetadata good = store::instrument_metadata(perpetual());

    EXPECT_NE(refused(with(good, "scoof.instrument.version", "2")).find("scoof.instrument.version"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.version", std::nullopt)).find("scoof.instrument.version"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.kind", "option")).find("scoof.instrument.kind"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.id", "BTC")).find("scoof.instrument.id"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.price_increment", "a tenth")).find("scoof.instrument.price_increment"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.size_increment", "1.")).find("scoof.instrument.size_increment"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.min_quantity", "-1")).find("scoof.instrument.min_quantity"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.min_quantity", std::nullopt)).find("missing"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.base_currency_precision", "eight")).find("base_currency_precision"), std::string::npos);
    EXPECT_NE(refused(with(good, "scoof.instrument.contract_size", std::nullopt)).find("scoof.instrument.contract_size"), std::string::npos);
    // What the model refuses: a step of zero, a settlement of another currency.
    EXPECT_FALSE(refused(with(good, "scoof.instrument.price_increment", "0.00")).empty());
    EXPECT_FALSE(refused(with(good, "scoof.instrument.settlement_currency", "BTC")).empty());
    // Of a future, dates out of order, or none.
    const FileMetadata dated = store::instrument_metadata(future());
    EXPECT_FALSE(refused(with(dated, "scoof.instrument.expiration", "1790000000000")).empty());
    EXPECT_NE(refused(with(dated, "scoof.instrument.activation", "soon")).find("scoof.instrument.activation"), std::string::npos);
}

TEST(InstrumentMetadataTest, AWrittenFileSaysWhatItIsOf) {
    const auto path = store::test::temp_path("libstore_instrument_metadata");
    const Instrument instrument = perpetual();
    {
        auto writer = store::ParquetWriter<TradeTick>::create(path, store::instrument_options<TradeTick>(instrument));
        ASSERT_TRUE(writer) << writer.error().detail;
        const auto trade = TradeTick::from(spec_of(instrument).id(), Price<>(6700010, 2), Quantity<>(5, 2), AggressorSide::Buyer, "1", 60'000ms, 60'000ms);
        ASSERT_TRUE(trade);
        ASSERT_TRUE(writer->write(*trade));
        ASSERT_TRUE(writer->close());
    }

    const auto metadata = store::read_file_metadata(path);
    ASSERT_TRUE(metadata) << metadata.error().detail;
    EXPECT_EQ(store::metadata_value(*metadata, "scoof.instrument.id"), "BTC-USDT-SWAP.OKX");
    // Arrow's own beside it, of the schema.
    EXPECT_TRUE(store::metadata_value(*metadata, "ARROW:schema"));
    const auto read = store::read_instrument(path);
    ASSERT_TRUE(read) << read.error().detail;
    EXPECT_EQ(*read, std::optional<Instrument>(instrument));
    std::filesystem::remove(path);
}

TEST(InstrumentMetadataTest, AFileOfNoInstrumentOrNoneOfParquetsIsSaidSo) {
    // As written before files said what they were of.
    const auto path = store::test::temp_path("libstore_no_instrument");
    store::test::write_parquet(path, {{"price", store::test::int64s({1, 2})}});
    const auto none = store::read_instrument(path);
    ASSERT_TRUE(none) << none.error().detail;
    EXPECT_FALSE(*none);

    // Not Parquet, or not there: failures, as of the file.
    std::ofstream(path) << "not parquet";
    const auto garbage = store::read_file_metadata(path);
    ASSERT_FALSE(garbage);
    EXPECT_EQ(garbage.error().errc, StoreErrc::open_failed);
    std::filesystem::remove(path);
    const auto missing = store::read_instrument(path);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().errc, StoreErrc::open_failed);
}
