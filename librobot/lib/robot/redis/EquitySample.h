#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>

#include "model/domain/Money.h"
#include "model/schema/Field.h"
#include "model/schema/Schema.h"

namespace scoof::robot {
    // What the positions have made in one currency since the robot started, at one time: a
    // point of the equity curve a RedisPublisher writes. Not the account's balance, which the
    // engines do not keep. `unmarked` counts the open positions left out of `unrealized_pnl`,
    // as there was no price to value them at.
    struct EquitySample final {
        std::chrono::milliseconds ts{};
        std::string currency;
        Money<> realized_pnl{0, 0};
        Money<> unrealized_pnl{0, 0};
        Money<> funding{0, 0};
        Money<> commissions{0, 0};
        Money<> pnl{0, 0}; // their sum, commissions taken off
        std::uint64_t unmarked = 0;
    };
}

namespace scoof {
    // Written only: it is what the robot works out, not what it reads.
    template<>
    struct Schema<robot::EquitySample> {
        static constexpr std::string_view name = "equity";

        static constexpr std::tuple fields{
            Field{"ts", [](const robot::EquitySample& sample) { return sample.ts; }},
            Field{"currency", [](const robot::EquitySample& sample) { return std::string_view(sample.currency); }},
            Field{"realized_pnl", [](const robot::EquitySample& sample) { return sample.realized_pnl; }},
            Field{"unrealized_pnl", [](const robot::EquitySample& sample) { return sample.unrealized_pnl; }},
            Field{"funding", [](const robot::EquitySample& sample) { return sample.funding; }},
            Field{"commissions", [](const robot::EquitySample& sample) { return sample.commissions; }},
            Field{"pnl", [](const robot::EquitySample& sample) { return sample.pnl; }},
            Field{"unmarked", [](const robot::EquitySample& sample) { return sample.unmarked; }},
        };
    };
}
