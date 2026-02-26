#include "Currency.h"

#include <utility>
#include <boost/unordered/unordered_flat_map.hpp>

namespace core::algo {
    static boost::unordered_flat_map<std::string_view, Currency> name_to_currency = {
        {"EUR", Currency::EUR},
        {"USDT", Currency::USDT},
        {"BTC", Currency::BTC},
        {"ETH", Currency::ETH}
    };

    std::string_view to_string(const Currency currency) noexcept {
        switch (currency) {
            case Currency::BTC:  return "BTC";
            case Currency::EUR:  return "EUR";
            case Currency::USDT: return "USDT";
            case Currency::ETH:  return "ETH";
            default: std::unreachable();
        }
    }

    std::optional<Currency> to_currency(const std::string_view name) noexcept {
        const auto f = name_to_currency.find(name);
        if (f == name_to_currency.end()) {
            return std::nullopt;
        }

        return f->second;
    }
}
