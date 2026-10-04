#pragma once

#include <cstddef>
#include <functional>
#include <ranges>
#include <string_view>
#include <unordered_map>

#include "domain/Currency.h"
#include "str/CString.h"

namespace scoof {
    // The currencies known, by symbol, with the precision their amounts are kept at: where
    // balances that come without one, as Bybit's wallet updates do, get theirs. Not thread-safe.
    //
    // References to currencies stay valid as others are added; replacing one changes it in
    // place.
    class Currencies final {
    public:
        // Adds `currency`, or replaces the one of the same symbol. Returns it as stored.
        const Currency& add(const Currency& currency) {
            if (const auto it = _by_symbol.find(currency.symbol()); it != _by_symbol.end()) {
                it->second = currency;
                return it->second;
            }
            // The symbol fits, as a Currency's does.
            return _by_symbol.emplace(Key::from_unchecked(currency.symbol()), currency).first->second;
        }

        // Null if there is none of that symbol.
        [[nodiscard]]
        const Currency* find(const std::string_view symbol) const noexcept {
            const auto it = _by_symbol.find(symbol);
            return it == _by_symbol.end() ? nullptr : &it->second;
        }

        // Every currency, in no particular order.
        [[nodiscard]]
        auto all() const noexcept {
            return std::views::values(_by_symbol);
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _by_symbol.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _by_symbol.empty();
        }

    private:
        using Key = CString<Currency::MAX_SYM_LEN>;

        std::unordered_map<Key, Currency, std::hash<Key>, std::equal_to<>> _by_symbol;
    };
}
