#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>
#include <unordered_map>

#include "common/DecimalText.h"
#include "decimal/DynamicPrecision.h"
#include "decimal/FixedValue.h"
#include "decimal/details/MathUtils.h"
#include "domain/InstrumentId.h"
#include "domain/Quantity.h"
#include "instrument/InstrumentSpec.h"
#include "str/CString.h"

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
            protocol::Decimal base = size;
            if (const auto per_contract = find(inst_id)) {
                SignedFixedValue raw = 0;
                const unsigned precision = size.precision() + per_contract->precision();
                if (precision >= DYNAMIC_PRECISION || !details::checked_mul(size.raw(), per_contract->raw(), raw)) {
                    return std::nullopt;
                }
                base = protocol::Decimal(raw, static_cast<FixedPrecision>(precision));
            }
            if (base.raw() < 0) {
                return std::nullopt;
            }
            return spec.make_quantity(Quantity<>(static_cast<FixedValue>(base.raw()), base.precision()));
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
