#pragma once

namespace scoof::binance {
    // GET /fapi/v1/positionSide/dual: whether the account holds a long and a short of each
    // contract apart (hedge mode), rather than one net position (one-way mode).
    struct PositionMode final {
        bool dual_side_position = false;
    };
}
