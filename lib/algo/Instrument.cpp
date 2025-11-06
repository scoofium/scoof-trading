#include "Instrument.h"

#include <boost/unordered/unordered_flat_map.hpp>

namespace core::algo {
    static boost::unordered::unordered_flat_map<std::pmr::string, Instrument> name_to_instrument = {
        {"BTC-EUR", Instrument::BTC_EUR},
        {"ETH-EUR", Instrument::ETH_EUR},
    };

    std::string_view to_string(const Instrument inst) noexcept {
        switch (inst) {
            case Instrument::BTC_EUR: return "BTC-EUR";
            case Instrument::ETH_EUR: return "ETH-EUR";
            default: std::unreachable();
        }
    }

    std::optional<Instrument> to_instrument(const std::string_view name) noexcept {
        char buffer[2024];
        std::pmr::monotonic_buffer_resource mr{buffer, sizeof(buffer)};
        std::pmr::string key{&mr};
        key = name;

        const auto f = name_to_instrument.find(key); // TODO allocation
        if (f == name_to_instrument.end()) {
            return std::nullopt;
        }

        return f->second;
    }

    std::pair<Currency, Currency> to_currencies(Instrument inst) noexcept {
        switch (inst) {
            case Instrument::BTC_EUR: return std::make_pair(Currency::BTC, Currency::EUR);
            case Instrument::ETH_EUR: return std::make_pair(Currency::ETH, Currency::EUR);
            default: std::unreachable();
        }
    }
}
