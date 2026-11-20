#pragma once

#include <array>
#include <string_view>

#include "model/bar/Bar.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/order/Order.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/MarkedPosition.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "quest/table/QuestTable.h"

// The tables of the model's types, kept together: they are libquest's, not the model's.
namespace scoof::quest {
    template<>
    struct QuestTable<TradeTick> {
        static constexpr std::string_view table = "trades";
        static constexpr std::string_view designated = field_name<TradeTick>("ts_venue");
        static constexpr std::array dedup_keys{field_name<TradeTick>("instrument"), field_name<TradeTick>("trade_id")};
        static constexpr auto symbols = NO_NAMES;
        static constexpr auto omitted = NO_NAMES;
    };

    template<>
    struct QuestTable<QuoteTick> {
        static constexpr std::string_view table = "quotes";
        static constexpr std::string_view designated = field_name<QuoteTick>("ts_venue");
        static constexpr auto dedup_keys = NO_NAMES;
        static constexpr auto symbols = NO_NAMES;
        static constexpr auto omitted = NO_NAMES;
    };

    template<>
    struct QuestTable<Bar> {
        static constexpr std::string_view table = "bars";
        static constexpr std::string_view designated = field_name<Bar>("ts_venue");
        static constexpr std::array dedup_keys{field_name<Bar>("bar_type")};
        static constexpr auto symbols = NO_NAMES;
        static constexpr auto omitted = NO_NAMES;
    };

    template<>
    struct QuestTable<FundingRate> {
        static constexpr std::string_view table = "funding";
        static constexpr std::string_view designated = field_name<FundingRate>("ts_venue");
        static constexpr std::array dedup_keys{field_name<FundingRate>("instrument")};
        static constexpr auto symbols = NO_NAMES;
        static constexpr auto omitted = NO_NAMES;
    };

    template<>
    struct QuestTable<Liquidation> {
        static constexpr std::string_view table = "liquidations";
        static constexpr std::string_view designated = field_name<Liquidation>("ts_venue");
        static constexpr auto dedup_keys = NO_NAMES;
        static constexpr auto symbols = NO_NAMES;
        static constexpr auto omitted = NO_NAMES;
    };

    template<>
    struct QuestTable<OrderFilled> {
        static constexpr std::string_view table = "fills";
        static constexpr std::string_view designated = field_name<OrderFilled>("ts_venue");
        static constexpr std::array dedup_keys{field_name<OrderFilled>("instrument"), field_name<OrderFilled>("trade_id")};
        static constexpr std::array symbols{field_name<OrderFilled>("commission_currency")};
        static constexpr auto omitted = NO_NAMES;
    };

    // An order after each event: the order's events count them, so that two rows of one time
    // are still two.
    template<>
    struct QuestTable<Order> {
        static constexpr std::string_view table = "orders";
        static constexpr std::string_view designated = field_name<Order>("ts_last_local");
        static constexpr std::array dedup_keys{field_name<Order>("client_order_id"), field_name<Order>("events")};
        static constexpr auto symbols = NO_NAMES;
        static constexpr auto omitted = NO_NAMES;
    };

    // A position each time it was valued here: its ts_local, as it may be valued when nothing
    // the venue said changed it. Its commissions, one a currency, are left out: each fill's is
    // in the fills table.
    template<>
    struct QuestTable<MarkedPosition> {
        static constexpr std::string_view table = "positions";
        static constexpr std::string_view designated = field_name<MarkedPosition>("ts_local");
        static constexpr std::array dedup_keys{field_name<MarkedPosition>("instrument")};
        static constexpr auto symbols = NO_NAMES;
        static constexpr std::array omitted{field_name<MarkedPosition>("commissions")};
    };
}
