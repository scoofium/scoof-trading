#include "Currency.h"

#include <utility>
#include <boost/unordered/unordered_flat_map.hpp>

namespace core::algo {
    static boost::unordered_flat_map<std::pmr::string, Currency> name_to_currency = {
        {"EUR", Currency::EUR},
        {"BTC", Currency::BTC},
        {"ETH", Currency::ETH}
    };

    std::string_view to_string(Currency currency) noexcept {
        switch (currency) {
            case Currency::BTC: return "BTC";
            case Currency::EUR: return "EUR";
            case Currency::ETH: return "ETH";
            default: std::unreachable();
        }
    }

    std::optional<Currency> to_currency(std::string_view name) noexcept {
        char buffer[2024];
        std::pmr::monotonic_buffer_resource mr{buffer, sizeof(buffer)};
        std::pmr::string key{&mr};
        key = name;

        const auto f = name_to_currency.find(key); // TODO allocation
        if (f == name_to_currency.end()) {
            return std::nullopt;
        }

        return f->second;
    }
}
