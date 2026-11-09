#include "store/metadata/InstrumentMetadata.h"

#include <chrono>
#include <cstdint>
#include <format>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/CryptoFuture.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/InstrumentSpec.h"
#include "store/StoreErrc.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/str/WholeNumber.h"

namespace scoof::store {
    namespace {
        std::string key_of(const std::string_view name) {
            return std::format("{}{}", INSTRUMENT_METADATA_PREFIX, name);
        }

        StoreError invalid(const std::string_view name, const std::string_view why) {
            return StoreError{StoreErrc::invalid_value, std::format("{}: {}", key_of(name), why)};
        }

        // What writes the keys, in the order they are given.
        struct Writer final {
            FileMetadata metadata;

            void put(const std::string_view name, std::string value) {
                metadata.emplace_back(key_of(name), std::move(value));
            }

            template<typename F>
            void put_optional(const std::string_view name, const std::optional<F>& value) {
                if (value) {
                    put(name, std::format("{}", *value));
                }
            }

            void put_currency(const std::string_view name, const Currency& currency) {
                put(name, std::string(currency.symbol()));
                put(std::format("{}_precision", name), std::format("{}", currency.precision()));
            }
        };

        // What reads them back, each by its name, failing for the first not as written.
        struct Reader final {
            const FileMetadata& metadata;

            [[nodiscard]]
            std::optional<std::string_view> find(const std::string_view name) const {
                return metadata_value(metadata, key_of(name));
            }

            [[nodiscard]]
            std::expected<std::string_view, StoreError> text(const std::string_view name) const {
                const auto value = find(name);
                if (!value) {
                    return std::unexpected(invalid(name, "missing"));
                }
                return *value;
            }

            // A decimal at the precision of the digits it is written with, so that "0.10"
            // reads back as 0.10, of precision 2, as it was written.
            template<typename F>
            [[nodiscard]]
            std::expected<F, StoreError> decimal(const std::string_view name) const {
                const auto value = text(name);
                if (!value) {
                    return std::unexpected(value.error());
                }
                const std::size_t point = value->find('.');
                const std::size_t precision = point == std::string_view::npos ? 0 : value->size() - point - 1;
                const auto parsed = precision < DYNAMIC_PRECISION ? F::from(*value, static_cast<FixedPrecision>(precision)) : std::nullopt;
                if (!parsed || value->empty() || value->back() == '.') {
                    return std::unexpected(invalid(name, std::format("'{}' is no decimal of its kind", *value)));
                }
                return *parsed;
            }

            template<typename F>
            [[nodiscard]]
            std::expected<std::optional<F>, StoreError> optional_decimal(const std::string_view name) const {
                if (!find(name)) {
                    return std::optional<F>{};
                }
                auto value = decimal<F>(name);
                if (!value) {
                    return std::unexpected(value.error());
                }
                return std::optional<F>(*value);
            }

            [[nodiscard]]
            std::expected<Currency, StoreError> currency(const std::string_view name) const {
                const auto symbol = text(name);
                if (!symbol) {
                    return std::unexpected(symbol.error());
                }
                const std::string precision_name = std::format("{}_precision", name);
                const auto precision_text = text(precision_name);
                if (!precision_text) {
                    return std::unexpected(precision_text.error());
                }
                const auto precision = whole_number<FixedPrecision>(*precision_text);
                if (!precision) {
                    return std::unexpected(invalid(precision_name, std::format("'{}' is no precision", *precision_text)));
                }
                const auto currency = Currency::from(*precision, *symbol);
                if (!currency) {
                    return std::unexpected(invalid(name, std::format("'{}' of precision {} is no currency", *symbol, *precision)));
                }
                return *currency;
            }

            [[nodiscard]]
            std::expected<VenueTime, StoreError> time(const std::string_view name) const {
                const auto value = text(name);
                if (!value) {
                    return std::unexpected(value.error());
                }
                const auto milliseconds = whole_number<std::int64_t>(*value);
                if (!milliseconds) {
                    return std::unexpected(invalid(name, std::format("'{}' is no time in milliseconds", *value)));
                }
                return VenueTime(std::chrono::milliseconds(*milliseconds));
            }
        };

        // The spec every kind has.
        std::expected<InstrumentSpec, StoreError> spec_from(const Reader& reader) {
            const auto id_text = reader.text("id");
            if (!id_text) {
                return std::unexpected(id_text.error());
            }
            const auto id = InstrumentId::from(*id_text);
            if (!id) {
                return std::unexpected(invalid("id", std::format("'{}' is no instrument id", *id_text)));
            }
            const auto price_increment = reader.decimal<Price<>>("price_increment");
            const auto size_increment = reader.decimal<Quantity<>>("size_increment");
            const auto min_quantity = reader.decimal<Quantity<>>("min_quantity");
            const auto max_quantity = reader.optional_decimal<Quantity<>>("max_quantity");
            const auto min_notional = reader.optional_decimal<Money<>>("min_notional");
            const auto max_market_quantity = reader.optional_decimal<Quantity<>>("max_market_quantity");
            for (const StoreError* error: {price_increment ? nullptr : &price_increment.error(), size_increment ? nullptr : &size_increment.error(),
                                           min_quantity ? nullptr : &min_quantity.error(), max_quantity ? nullptr : &max_quantity.error(),
                                           min_notional ? nullptr : &min_notional.error(), max_market_quantity ? nullptr : &max_market_quantity.error()}) {
                if (error != nullptr) {
                    return std::unexpected(*error);
                }
            }
            const auto spec = InstrumentSpec::from(*id, *price_increment, *size_increment, *min_quantity, *max_quantity, *min_notional, *max_market_quantity);
            if (!spec) {
                return std::unexpected(invalid("id", "the model refuses its steps or limits: a step of zero, or a minimum above a maximum"));
            }
            return *spec;
        }
    }

    FileMetadata instrument_metadata(const Instrument& instrument) {
        Writer writer;
        const InstrumentSpec& spec = spec_of(instrument);
        writer.put("version", std::string(INSTRUMENT_METADATA_VERSION));
        writer.put("kind", std::visit([]<typename K>(const K&) -> std::string {
                       if constexpr (std::is_same_v<K, CurrencyPair>) {
                           return "pair";
                       } else if constexpr (std::is_same_v<K, CryptoPerpetual>) {
                           return "perpetual";
                       } else {
                           return "future";
                       }
                   }, instrument));
        writer.put("id", std::string(spec.id().value()));
        writer.put("price_increment", std::format("{}", spec.price_increment()));
        writer.put("size_increment", std::format("{}", spec.size_increment()));
        writer.put("min_quantity", std::format("{}", spec.min_quantity()));
        writer.put_optional("max_quantity", spec.max_quantity());
        writer.put_optional("max_market_quantity", spec.max_market_quantity());
        writer.put_optional("min_notional", spec.min_notional());
        std::visit([&writer]<typename K>(const K& kind) {
            writer.put_currency("base_currency", kind.base_currency());
            writer.put_currency("quote_currency", kind.quote_currency());
            if constexpr (!std::is_same_v<K, CurrencyPair>) {
                writer.put_currency("settlement_currency", kind.settlement_currency());
                writer.put("contract_size", std::format("{}", kind.contract_size()));
            }
            if constexpr (std::is_same_v<K, CryptoFuture>) {
                writer.put("activation", std::format("{}", kind.activation().since_epoch().count()));
                writer.put("expiration", std::format("{}", kind.expiration().since_epoch().count()));
            }
        }, instrument);
        return std::move(writer.metadata);
    }

    std::expected<std::optional<Instrument>, StoreError> instrument_from_metadata(const FileMetadata& metadata) {
        const Reader reader{metadata};
        const auto version = reader.find("version");
        if (!version) {
            // Of no instrument at all, as before instruments were written; or of keys without
            // their version, which no writer of them leaves out.
            for (const auto& [key, value]: metadata) {
                if (std::string_view(key).starts_with(INSTRUMENT_METADATA_PREFIX)) {
                    return std::unexpected(invalid("version", "missing, of an instrument's other keys"));
                }
            }
            return std::optional<Instrument>{};
        }
        if (*version != INSTRUMENT_METADATA_VERSION) {
            return std::unexpected(invalid("version", std::format("'{}', where {} is read", *version, INSTRUMENT_METADATA_VERSION)));
        }
        const auto kind = reader.text("kind");
        if (!kind) {
            return std::unexpected(kind.error());
        }
        const auto spec = spec_from(reader);
        if (!spec) {
            return std::unexpected(spec.error());
        }
        const auto base = reader.currency("base_currency");
        if (!base) {
            return std::unexpected(base.error());
        }
        const auto quote = reader.currency("quote_currency");
        if (!quote) {
            return std::unexpected(quote.error());
        }
        if (*kind == "pair") {
            const auto pair = CurrencyPair::from(*spec, *base, *quote);
            if (!pair) {
                return std::unexpected(invalid("quote_currency", "the same as the base currency"));
            }
            return std::optional<Instrument>(*pair);
        }
        if (*kind != "perpetual" && *kind != "future") {
            return std::unexpected(invalid("kind", std::format("'{}', not pair, perpetual or future", *kind)));
        }
        const auto settlement = reader.currency("settlement_currency");
        if (!settlement) {
            return std::unexpected(settlement.error());
        }
        const auto contract_size = reader.decimal<Quantity<>>("contract_size");
        if (!contract_size) {
            return std::unexpected(contract_size.error());
        }
        if (*kind == "perpetual") {
            const auto perpetual = CryptoPerpetual::from(*spec, *base, *quote, *settlement, *contract_size);
            if (!perpetual) {
                return std::unexpected(invalid("settlement_currency", "the model refuses it: of other than the quote currency, or of a contract size of zero"));
            }
            return std::optional<Instrument>(*perpetual);
        }
        const auto activation = reader.time("activation");
        if (!activation) {
            return std::unexpected(activation.error());
        }
        const auto expiration = reader.time("expiration");
        if (!expiration) {
            return std::unexpected(expiration.error());
        }
        const auto future = CryptoFuture::from(*spec, *base, *quote, *settlement, *activation, *expiration, *contract_size);
        if (!future) {
            return std::unexpected(invalid("expiration", "the model refuses it: before its activation, of other than the quote currency, or of a contract size of zero"));
        }
        return std::optional<Instrument>(*future);
    }

    std::expected<std::optional<Instrument>, StoreError> read_instrument(const std::filesystem::path& path) {
        const auto metadata = read_file_metadata(path);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        auto instrument = instrument_from_metadata(*metadata);
        if (!instrument) {
            return std::unexpected(StoreError{instrument.error().errc, std::format("{}: {}", path.string(), instrument.error().detail)});
        }
        return instrument;
    }
}
