#include "InstrumentConverter.h"

#include "decimal/DynamicPrecision.h"
#include "decimal/details/MathUtils.h"
#include "instrument/InstrumentSpec.h"
#include "okx/Symbology.h"

namespace scoof::adapter::okx::details {
    namespace {
        using protocol::Decimal;

        Price<> to_price(const Decimal value) noexcept {
            return Price<>(value.raw(), value.precision());
        }

        // Nothing for a negative value, which a quantity cannot be.
        std::optional<Quantity<>> to_quantity(const Decimal value) noexcept {
            if (value.raw() < 0) {
                return std::nullopt;
            }
            return Quantity<>(static_cast<FixedValue>(value.raw()), value.precision());
        }

        // `a` times `b`, exactly; nothing when it does not fit.
        std::optional<Decimal> product(const Decimal a, const Decimal b) noexcept {
            SignedFixedValue raw = 0;
            const unsigned precision = a.precision() + b.precision();
            if (precision >= DYNAMIC_PRECISION || !scoof::details::checked_mul(a.raw(), b.raw(), raw)) {
                return std::nullopt;
            }
            return Decimal(raw, static_cast<FixedPrecision>(precision));
        }

        // A size in the model's terms: times `per_contract` for a linear contract.
        std::optional<Quantity<>> size(const Decimal value, const std::optional<Decimal> per_contract) noexcept {
            if (!per_contract) {
                return to_quantity(value);
            }
            const auto base = product(value, *per_contract);
            return base ? to_quantity(*base) : std::nullopt;
        }

        // The base and quote currencies of an underlying, "BTC-USDT".
        std::array<std::string_view, 2> split(const std::string_view underlying) noexcept {
            const auto dash = underlying.find('-');
            if (dash == std::string_view::npos) {
                return {underlying, std::string_view()};
            }
            return {underlying.substr(0, dash), underlying.substr(dash + 1)};
        }

        bool derivative(const api::InstType type) noexcept {
            return type == api::InstType::Swap || type == api::InstType::Futures;
        }

        std::optional<InstrumentSpec> spec_of(const api::InstrumentInfo& info) {
            const auto id = instrument_id(info.inst_id);
            const auto per_contract = base_per_contract(info);
            const auto size_increment = size(info.lot_size, per_contract);
            const auto min_quantity = size(info.min_size, per_contract);
            const auto max_quantity = info.max_limit_size ? size(*info.max_limit_size, per_contract) : std::nullopt;
            if (!id || !size_increment || !min_quantity || (info.max_limit_size && !max_quantity)) {
                return std::nullopt;
            }
            return InstrumentSpec::from(*id, to_price(info.tick_size), *size_increment, *min_quantity, max_quantity);
        }

        // As expected<Instrument>, the result of a kind's from(), which is optional.
        template<typename Kind>
        std::expected<Instrument, SkipReason> made(const std::optional<Kind>& kind) {
            if (!kind) {
                return std::unexpected(SkipReason::invalid);
            }
            return Instrument(*kind);
        }
    }

    std::array<std::string_view, 3> currency_symbols(const api::InstrumentInfo& info) noexcept {
        if (!derivative(info.inst_type)) {
            return {info.base_ccy, info.quote_ccy, std::string_view()};
        }
        const auto [base, quote] = split(info.underlying);
        return {base, quote, info.settle_ccy};
    }

    std::optional<protocol::Decimal> base_per_contract(const api::InstrumentInfo& info) noexcept {
        if (!derivative(info.inst_type) || info.contract_type != api::ContractType::Linear || !info.contract_value) {
            return std::nullopt;
        }
        // A linear contract is worth an amount of its base currency.
        if (info.contract_value_ccy != split(info.underlying)[0]) {
            return std::nullopt;
        }
        return info.contract_multiplier ? product(*info.contract_value, *info.contract_multiplier) : info.contract_value;
    }

    std::expected<Instrument, SkipReason> to_instrument(const api::InstrumentInfo& info, const Currencies& currencies) {
        if (info.inst_type == api::InstType::Margin || info.inst_type == api::InstType::Option || info.state == api::InstrumentState::Test) {
            return std::unexpected(SkipReason::unsupported);
        }
        const auto [base_symbol, quote_symbol, settle_symbol] = currency_symbols(info);
        const Currency* base = currencies.find(base_symbol);
        const Currency* quote = currencies.find(quote_symbol);
        const auto spec = spec_of(info);
        if (!spec || base == nullptr || quote == nullptr) {
            return std::unexpected(SkipReason::invalid);
        }
        if (info.inst_type == api::InstType::Spot) {
            return made(CurrencyPair::from(*spec, *base, *quote));
        }

        const Currency* settlement = currencies.find(settle_symbol);
        if (settlement == nullptr || !info.contract_type) {
            return std::unexpected(SkipReason::invalid);
        }
        // A linear contract whose worth is not in its base currency would be sized wrongly.
        const bool inverse = *info.contract_type == api::ContractType::Inverse;
        if (!inverse && !base_per_contract(info)) {
            return std::unexpected(SkipReason::invalid);
        }
        if (info.inst_type == api::InstType::Swap) {
            return made(CryptoPerpetual::from(*spec, *base, *quote, *settlement, inverse));
        }
        if (!info.list_time || !info.expiry_time) {
            return std::unexpected(SkipReason::invalid);
        }
        return made(CryptoFuture::from(*spec, *base, *quote, *settlement, inverse, *info.list_time, *info.expiry_time));
    }
}
