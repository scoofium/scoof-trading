#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "protocol/common/DecimalText.h"

namespace scoof::okx {
    // A change of the account's balance, from GET /api/v5/account/bills: a trade's, a
    // transfer's, a funding fee's. `type` and `sub_type` say which, as OKX numbers them: type
    // "8" is funding, sub-type "173" paid and "174" received. Fields OKX leaves empty, such as the
    // instrument of a transfer, are absent, or empty strings; the balance itself, which OKX gives to more digits
    // than a Decimal holds, is not read.
    struct Bill final {
        protocol::Decimal bal_chg{0, 0}; // what the balance changed by, below zero when it fell
        std::string bill_id;
        std::string ccy;
        std::string inst_id;   // empty for none
        std::string inst_type; // likewise
        std::optional<protocol::Decimal> px;
        std::string sub_type;
        std::optional<protocol::Decimal> sz;
        std::chrono::milliseconds ts{};
        std::string type;
    };
}
