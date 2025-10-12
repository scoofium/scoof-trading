#pragma once
#include <cstddef>
#include <expected>
#include <boost/json.hpp>

#include "OkxError.h"

namespace core::okx {
    class SystemTime final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const SystemTime& t);

        std::size_t ts;
    };

    class Balance final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const Balance& t);

        double balance;
        double frozen_balance;
        double available_balance;
    };
}
