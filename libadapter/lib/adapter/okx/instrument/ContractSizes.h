#pragma once

#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <string_view>
#include <unordered_map>

#include "adapter/common/details/Decimals.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Quantity.h"
#include "model/instrument/InstrumentSpec.h"
#include "tools/str/CString.h"

namespace scoof::adapter::okx {
    // What one contract of each linear swap and future is worth in its base currency: OKX sizes
    // those in contracts, and the model in the base currency, as for spot. Inverse contracts,
    // which the model sizes in contracts too, and spot have none. Not thread-safe.
    class ContractSizes final {
    public:
        // Sets what one contract of `inst_id` is worth in its base currency; `inst_id` is OKX's.
        void set(const std::string_view inst_id, const protocol::Decimal base_per_contract) {
            // An InstrumentId holds the id with its venue, so the id alone fits.
            _by_id.insert_or_assign(Key::from_unchecked(inst_id.substr(0, InstrumentId::MAX_LEN)), base_per_contract);
        }

        void erase(const std::string_view inst_id) {
            if (const auto it = _by_id.find(inst_id); it != _by_id.end()) {
                _by_id.erase(it);
            }
        }

        // Nothing for an instrument OKX sizes as the model does.
        [[nodiscard]]
        std::optional<protocol::Decimal> find(const std::string_view inst_id) const noexcept {
            const auto it = _by_id.find(inst_id);
            return it == _by_id.end() ? std::nullopt : std::optional(it->second);
        }

        // `size`, as OKX sizes `inst_id`, as the model sizes it, at `spec`'s size precision:
        // times what a contract is worth, if it has a worth here. Nothing for a size below zero,
        // or one that does not fit the precision exactly, or overflows.
        [[nodiscard]]
        std::optional<Quantity<>> quantity(const InstrumentSpec& spec, const std::string_view inst_id, const protocol::Decimal size) const noexcept {
            const auto per_contract = find(inst_id);
            const auto base = per_contract ? adapter::details::product(size, *per_contract) : std::optional(size);
            return base ? adapter::details::quantity(spec, *base) : std::nullopt;
        }

        // The inverse of quantity(): `quantity`, as the model sizes `inst_id`, as OKX sizes it, in
        // contracts if a contract has a worth here: 0.015 BTC of 0.01 BTC contracts is 1.5.
        // Nothing when the contracts have no exact decimal, as 0.01 BTC of 0.03 BTC contracts;
        // whether OKX takes the size, a multiple of its lot, is OKX's to say.
        [[nodiscard]]
        std::optional<protocol::Decimal> contracts(const std::string_view inst_id, const Quantity<> quantity) const noexcept {
            if (quantity.raw() > static_cast<FixedValue>(std::numeric_limits<SignedFixedValue>::max())) {
                return std::nullopt;
            }
            const protocol::Decimal size(static_cast<SignedFixedValue>(quantity.raw()), quantity.precision());
            const auto per_contract = find(inst_id);
            return per_contract ? adapter::details::quotient(size, *per_contract) : std::optional(size);
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _by_id.size();
        }

    private:
        using Key = CString<InstrumentId::MAX_LEN>;

        std::unordered_map<Key, protocol::Decimal, std::hash<Key>, std::equal_to<>> _by_id;
    };
}
