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

        // Settled in the settle coin Bybit names; without one, in the base coin for inverse
        // contracts and the quote coin for linear ones.
        std::string_view settle_symbol(const api::Category category, const api::InstrumentInfo& info) noexcept {
            if (!info.settle_coin.empty()) {
                return info.settle_coin;
            }
            return category == api::Category::Inverse ? std::string_view(info.base_coin) : std::string_view(info.quote_coin);
        }

        std::optional<InstrumentSpec> spec_of(const api::Category category, const api::InstrumentInfo& info) {
            const auto id = instrument_id(category, info.symbol);
            const auto size_increment = to_quantity(info.qty_step);
            const auto min_quantity = to_quantity(info.min_order_qty);
            const auto max_quantity = to_quantity(info.max_order_qty);
            if (!id || !size_increment || !min_quantity || !max_quantity) {
                return std::nullopt;
            }
            const std::optional<Money<>> min_notional = info.min_notional ? std::optional(to_money(*info.min_notional)) : std::nullopt;
            return InstrumentSpec::from(*id, to_price(info.tick_size), *size_increment, *min_quantity, *max_quantity, min_notional);
        }
    }

    std::array<std::string_view, 3> currency_symbols(const api::InstrumentInfo& info) noexcept {
        return {info.base_coin, info.quote_coin, info.settle_coin};
    }

    std::expected<Instrument, SkipReason> to_instrument(const api::Category category, const api::InstrumentInfo& info, const Currencies& currencies) {
        if (category == api::Category::Option) {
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

        const Currency* settlement = currencies.find(settle_symbol(category, info));
        if (settlement == nullptr || !info.contract_type) {
            return std::unexpected(SkipReason::invalid);
        }
        const bool inverse = category == api::Category::Inverse;
        switch (*info.contract_type) {
            case api::ContractType::LinearPerpetual:
            case api::ContractType::InversePerpetual:
                return made(CryptoPerpetual::from(*spec, *base, *quote, *settlement, inverse));
            case api::ContractType::LinearFutures:
            case api::ContractType::InverseFutures:
                if (!info.launch_time || !info.delivery_time) {
                    return std::unexpected(SkipReason::invalid);
                }
                return made(CryptoFuture::from(*spec, *base, *quote, *settlement, inverse, *info.launch_time, *info.delivery_time));
        }
        return std::unexpected(SkipReason::invalid);
    }
}
