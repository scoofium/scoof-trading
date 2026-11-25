#include "adapter/bybit/details/InstrumentConverter.h"

#include <optional>

#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/common/details/Decimals.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof::adapter::bybit::details {
    namespace {
        using adapter::details::made;
        using adapter::details::to_money;
        using adapter::details::to_price;
        using adapter::details::to_quantity;

        // Settled in the settle coin Bybit names; without one, in the quote coin, as a linear
        // contract is.
        std::string_view settle_symbol(const api::InstrumentInfo& info) noexcept {
            return info.settle_coin.empty() ? std::string_view(info.quote_coin) : std::string_view(info.settle_coin);
        }

        [[nodiscard]]
        std::optional<InstrumentSpec> spec_of(const api::Category category, const api::InstrumentInfo& info) {
            const auto id = instrument_id(category, info.symbol);
            const auto size_increment = to_quantity(info.qty_step);
            const auto min_quantity = to_quantity(info.min_order_qty);
            const auto max_quantity = to_quantity(info.max_order_qty);
            const auto max_market_quantity = info.max_market_order_qty ? to_quantity(*info.max_market_order_qty) : std::nullopt;
            if (!id || !size_increment || !min_quantity || !max_quantity || (info.max_market_order_qty && !max_market_quantity)) {
                return std::nullopt;
            }
            const std::optional<Money> min_notional = info.min_notional ? std::optional(to_money(*info.min_notional)) : std::nullopt;
            return InstrumentSpec::from(*id, to_price(info.tick_size), *size_increment, *min_quantity, *max_quantity, min_notional, max_market_quantity);
        }
    }

    std::array<std::string_view, 3> currency_symbols(const api::InstrumentInfo& info) noexcept {
        return {info.base_coin, info.quote_coin, info.settle_coin};
    }

    std::expected<Instrument, SkipReason> to_instrument(const api::Category category, const api::InstrumentInfo& info, const Currencies& currencies) {
        // Inverse contracts are not modelled: see CryptoPerpetual.
        if (category == api::Category::Option || category == api::Category::Inverse) {
            return std::unexpected(SkipReason::unsupported);
        }
        if (info.status == api::InstrumentStatus::Closed) {
            return std::unexpected(SkipReason::closed);
        }

        const auto spec = spec_of(category, info);
        const Currency* base = currencies.find(info.base_coin);
        const Currency* quote = currencies.find(info.quote_coin);
        if (!spec || base == nullptr || quote == nullptr) {
            return std::unexpected(SkipReason::invalid);
        }
        if (category == api::Category::Spot) {
            return made(CurrencyPair::from(*spec, *base, *quote));
        }

        const Currency* settlement = currencies.find(settle_symbol(info));
        if (settlement == nullptr || !info.contract_type) {
            return std::unexpected(SkipReason::invalid);
        }
        // Bybit sizes linear contracts in the base coin, as the model does: a contract size of 1.
        switch (*info.contract_type) {
            case api::ContractType::LinearPerpetual:
                return made(CryptoPerpetual::from(*spec, *base, *quote, *settlement));
            case api::ContractType::LinearFutures:
                if (!info.launch_time || !info.delivery_time) {
                    return std::unexpected(SkipReason::invalid);
                }
                return made(CryptoFuture::from(*spec, *base, *quote, *settlement, *info.launch_time, *info.delivery_time));
            case api::ContractType::InversePerpetual:
            case api::ContractType::InverseFutures:
                return std::unexpected(SkipReason::unsupported);
        }
        return std::unexpected(SkipReason::invalid);
    }
}
