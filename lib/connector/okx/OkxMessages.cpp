#include "OkxMessages.h"

namespace core::okx {
    std::ostream &operator<<(std::ostream &os, const SystemTime &t) {
        return os << "ts: " << t.ts;
    }

    std::ostream & operator<<(std::ostream &os, const Balance &t) {
        return os << "bal: " << t.balance << " frozen: " << t.frozen_balance << " avail: " << t.available_balance;
    }
}