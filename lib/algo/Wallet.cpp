#include "Wallet.h"
#include <ostream>

namespace core::algo {
    std::ostream &operator<<(std::ostream &os, const Wallet &wallet) {
        for (auto& [ccy, bal]: wallet.m_balances) {
            os << to_string(ccy) << ": " << bal << std::endl;
        }

        return os;
    }
}