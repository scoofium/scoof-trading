#pragma once

#include <vector>

#include "adapter/bybit/protocol/msg/Wallet.h"

namespace scoof::bybit {
    // An account's balances, from GET /v5/account/wallet-balance: each wallet as the "wallet"
    // topic sends it, which sends one only when it changes.
    struct WalletBalance final {
        std::vector<Wallet> wallets;
    };
}
