#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string_view>

#include "model/instrument/Instrument.h"
#include "store/StoreError.h"
#include "store/metadata/FileMetadata.h"

namespace scoof::store {
    // An instrument, as the metadata of a Parquet file of its data, so that the file says what
    // it is of as the venue listed it when it was written: its tick and lot sizes, its limits,
    // its currencies, of a contract its contract size, of a future its dates. A backtest of the
    // file then needs no list of the venue's instruments beside it, nor the venue's own reader
    // of one.
    //
    // A key each, under INSTRUMENT_METADATA_PREFIX, so that any reader of Parquet's shows them
    // as they are, pyarrow's read_metadata() among them:
    //
    //   scoof.instrument.version             1, of the keys as they are here
    //   scoof.instrument.kind                pair, perpetual or future
    //   scoof.instrument.id                  BTCUSDT-LINEAR.BYBIT
    //   scoof.instrument.price_increment     0.10, at its precision: every digit is kept
    //   scoof.instrument.size_increment      0.001
    //   scoof.instrument.min_quantity        0.001
    //   scoof.instrument.max_quantity        1190.000, when there is one; so the next two
    //   scoof.instrument.max_market_quantity 500.000
    //   scoof.instrument.min_notional        5
    //   scoof.instrument.base_currency       BTC, with base_currency_precision 8; so quote_,
    //                                         and settlement_, of a contract
    //   scoof.instrument.contract_size       1, of a contract
    //   scoof.instrument.activation          of a future, in milliseconds since the epoch;
    //   scoof.instrument.expiration          so its expiration
    inline constexpr std::string_view INSTRUMENT_METADATA_PREFIX = "scoof.instrument.";
    inline constexpr std::string_view INSTRUMENT_METADATA_VERSION = "1";

    // `instrument` as metadata, for ParquetWriterOptions::metadata.
    [[nodiscard]]
    FileMetadata instrument_metadata(const Instrument& instrument);

    // The instrument `metadata` holds, made through the model's own checks; nothing if it holds
    // none, as a file written before instruments were. Fails for one that is not as
    // instrument_metadata() writes it: of another version, a key missing, a value that is none
    // of its kind's, or an instrument the model refuses, naming the key at fault.
    [[nodiscard]]
    std::expected<std::optional<Instrument>, StoreError> instrument_from_metadata(const FileMetadata& metadata);

    // Of the Parquet file at `path`, of its footer alone; fails too as read_file_metadata() does.
    [[nodiscard]]
    std::expected<std::optional<Instrument>, StoreError> read_instrument(const std::filesystem::path& path);
}
