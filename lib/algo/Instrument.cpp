#include "Instrument.h"

#include <boost/unordered/unordered_flat_map.hpp>

namespace core::algo {
    static boost::unordered::unordered_flat_map<std::string_view, Instrument> name_to_instrument = {
        {"BTC-USDT", Instrument::BTC_USDT},
        {"ETH-EUR", Instrument::ETH_EUR},
    };

    std::string_view to_string(const Instrument inst) noexcept {
        switch (inst) {
            case Instrument::BTC_USDT: return "BTC-USDT";
            case Instrument::ETH_EUR: return "ETH-EUR";
            default: std::unreachable();
        }
    }

    std::optional<Instrument> to_instrument(const std::string_view name) noexcept {
        const auto f = name_to_instrument.find(name); // TODO allocation
        if (f == name_to_instrument.end()) {
            return std::nullopt;
        }

        return f->second;
    }

    std::pair<Currency, Currency> to_currencies(const Instrument inst) noexcept {
        switch (inst) {
            case Instrument::BTC_USDT: return std::make_pair(Currency::BTC, Currency::USDT);
            case Instrument::ETH_EUR: return std::make_pair(Currency::ETH, Currency::EUR);
            default: std::unreachable();
        }
    }
}
