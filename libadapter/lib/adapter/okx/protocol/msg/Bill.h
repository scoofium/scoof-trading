#pragma once

#include <chrono>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A change of the account's balance, from GET /api/v5/account/bills: a trade's, a
    // transfer's, a funding fee's. `type` says which, as OKX numbers them: "8" is funding, paid
    // or received. The instrument is empty where there is none, as of a transfer; the balance
    // itself, which OKX gives to more digits than a Decimal holds, is not read.
    struct Bill final {
        protocol::Decimal bal_chg{0, 0}; // what the balance changed by, below zero when it fell
        std::string bill_id;
        std::string ccy;
        std::string inst_id;   // empty for none
        std::string inst_type; // likewise
        std::chrono::milliseconds ts{};
        std::string type;
    };
}
