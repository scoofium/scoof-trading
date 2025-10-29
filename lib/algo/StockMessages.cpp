#include "StockMessages.h"


namespace core::algo {
    std::ostream &operator<<(std::ostream &os, const SystemTime &t) {
        return os << "ts: " << t.ts;
    }

    std::ostream & operator<<(std::ostream &os, const Balance &t) {
        return os << "bal: " << t.balance << " frozen: " << t.frozen_balance << " avail: " << t.available_balance;
    }

    std::ostream &operator<<(std::ostream &os, const AccountBalance &t) {
        return os << " frozen: " << t.frozen_balance << " avail: " << t.available_balance << " totalEq: " << t.eqUsd;
    }

    std::ostream& operator<<(std::ostream& os, const Order& t) {
        return os << "amount: " << t.amount << " price: " << t.price << " ordId: " << t.ordId << " instrument: " << to_string(t.instrument) << "side: " << to_string(t.order_type);
    }

    std::ostream & operator<<(std::ostream &os, const OrderState &t) {
        return os << to_string(t);
    }

    std::ostream &operator<<(std::ostream &os, const Ticker &t) {
        return os << "askPrice: " << t.askPrice << " askAmount: " << t.askAmount
               << " bidPrice: " << t.bidPrice << " bidAmount: " << t.bidAmount
               << " ts: " << t.ts << " instId: " << to_string(t.instId);
    }
}