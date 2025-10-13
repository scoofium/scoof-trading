#pragma once
#include <cstddef>
#include <boost/json.hpp>

#include "algo/Instrument.h"

namespace core::okx {
    class SystemTime final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const SystemTime& t);

        const std::size_t ts;
    };

    class Balance final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const Balance& t);

        const std::double_t balance;
        const std::double_t frozen_balance;
        const std::double_t available_balance;
    };

    class Order final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const Order& t);

        const std::double_t amount;
        const std::double_t price;
        const std::size_t ordId;
        const algo::Instrument instrument;
    };
}