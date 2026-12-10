#include "adapter/binance/details/InstrumentConverter.h"

#include <optional>

#include "adapter/binance/instrument/Symbology.h"
#include "adapter/common/details/Decimals.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof::adapter::binance::details {
    namespace {
        using adapter::details::made;
        using adapter::details::to_money;
        using adapter::details::to_price;
        using adapter::details::to_quantity;

        [[nodiscard]]
        std::optional<InstrumentSpec> spec_of(const api::SymbolInfo& info) {
            const auto id = instrument_id(info.symbol);
            const auto size_increment = to_quantity(info.step_size);
            const auto min_quantity = to_quantity(info.min_quantity);
            const auto max_quantity = to_quantity(info.max_quantity);
            const auto max_market_quantity = info.max_market_quantity ? to_quantity(*info.max_market_quantity) : std::nullopt;
            if (!id || !size_increment || !min_quantity || !max_quantity || (info.max_market_quantity && !max_market_quantity)) {
                return std::nullopt;
            }
            const std::optional<Money> min_notional = info.min_notional ? std::optional(to_money(*info.min_notional)) : std::nullopt;
            return InstrumentSpec::from(*id, to_price(info.tick_size), *size_increment, *min_quantity, *max_quantity, min_notional, max_market_quantity);
        }

        // Whether a contract of `status` is gone or going: delivered, settled, or delisted. One
        // of a status the parser does not know is kept, as it is still listed.
        [[nodiscard]]
        bool closed(const std::optional<api::ContractStatus> status) noexcept {
            if (!status) {
                return false;
            }
            switch (*status) {
                case api::ContractStatus::Delivered:
                case api::ContractStatus::PreSettle:
                case api::ContractStatus::Settling:
                case api::ContractStatus::Close:
                    return true;
                case api::ContractStatus::PendingTrading:
                case api::ContractStatus::Trading:
                case api::ContractStatus::PreDelivering:
                case api::ContractStatus::Delivering:
                case api::ContractStatus::TradingHalt:
                case api::ContractStatus::TradingCancelOnly:
                    return false;
            }
            return false;
        }
    }

    std::array<std::string_view, 3> currency_symbols(const api::SymbolInfo& info) noexcept {
        return {info.base_asset, info.quote_asset, info.margin_asset};
    }

    std::expected<Instrument, SkipReason> to_instrument(const api::SymbolInfo& info, const Currencies& currencies) {
        if (!info.contract_type) {
            return std::unexpected(SkipReason::unsupported);
        }
        if (closed(info.status)) {
            return std::unexpected(SkipReason::closed);
        }

        const auto spec = spec_of(info);
        const Currency* base = currencies.find(info.base_asset);
        const Currency* quote = currencies.find(info.quote_asset);
        const Currency* settlement = currencies.find(info.margin_asset);
        if (!spec || base == nullptr || quote == nullptr || settlement == nullptr) {
            return std::unexpected(SkipReason::invalid);
        }
        // Binance sizes its USDⓈ-M contracts in the base asset, as the model does: a contract
        // size of 1.
        switch (*info.contract_type) {
            case api::ContractType::Perpetual:
            case api::ContractType::TradifiPerpetual:
            case api::ContractType::PerpetualDelivering: // a perpetual being delisted, at its delivery date
                return made(CryptoPerpetual::from(*spec, *base, *quote, *settlement));
            // Dated futures are not modelled: nothing would settle them at their delivery.
            case api::ContractType::CurrentMonth:
            case api::ContractType::NextMonth:
            case api::ContractType::CurrentQuarter:
            case api::ContractType::NextQuarter:
                return std::unexpected(SkipReason::unsupported);
        }
        return std::unexpected(SkipReason::invalid);
    }
}
