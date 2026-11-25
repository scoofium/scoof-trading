#include "adapter/okx/details/InstrumentConverter.h"

#include "adapter/common/details/Decimals.h"
#include "adapter/okx/instrument/Symbology.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof::adapter::okx::details {
    namespace api = scoof::okx;

    namespace {
        using adapter::details::made;
        using adapter::details::product;
        using adapter::details::to_price;
        using adapter::details::to_quantity;
        using protocol::Decimal;

        // A size in the model's terms: times `per_contract` for a linear contract.
        [[nodiscard]]
        std::optional<Quantity> size(const Decimal value, const std::optional<Decimal> per_contract) noexcept {
            const auto base = per_contract ? product(value, *per_contract) : std::optional(value);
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

        [[nodiscard]]
        std::optional<InstrumentSpec> spec_of(const api::InstrumentInfo& info) {
            const auto id = instrument_id(info.inst_id);
            const auto per_contract = base_per_contract(info);
            const auto size_increment = size(info.lot_size, per_contract);
            const auto min_quantity = size(info.min_size, per_contract);
            const auto max_quantity = info.max_limit_size ? size(*info.max_limit_size, per_contract) : std::nullopt;
            // A derivative's maxMktSz is in contracts; a pair's is in the quote currency, as
            // maxMktAmt is, and so no quantity at all: it is left out.
            const bool market_in_contracts = derivative(info.inst_type) && info.max_market_size;
            const auto max_market_quantity = market_in_contracts ? size(*info.max_market_size, per_contract) : std::nullopt;
            if (!id || !size_increment || !min_quantity || (info.max_limit_size && !max_quantity) || (market_in_contracts && !max_market_quantity)) {
                return std::nullopt;
            }
            return InstrumentSpec::from(*id, to_price(info.tick_size), *size_increment, *min_quantity, max_quantity, std::nullopt, max_market_quantity);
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
        // Inverse contracts are not modelled: see CryptoPerpetual.
        if (*info.contract_type == api::ContractType::Inverse) {
            return std::unexpected(SkipReason::unsupported);
        }
        // A linear contract whose worth is not in its base currency would be sized wrongly.
        const auto per_contract = base_per_contract(info);
        const auto contract_size = per_contract ? to_quantity(*per_contract) : std::nullopt;
        if (!contract_size) {
            return std::unexpected(SkipReason::invalid);
        }
        if (info.inst_type == api::InstType::Swap) {
            return made(CryptoPerpetual::from(*spec, *base, *quote, *settlement, *contract_size));
        }
        if (!info.list_time || !info.expiry_time) {
            return std::unexpected(SkipReason::invalid);
        }
        return made(CryptoFuture::from(*spec, *base, *quote, *settlement, *info.list_time, *info.expiry_time, *contract_size));
    }
}
