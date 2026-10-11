#pragma once

#include <string_view>

#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"

namespace scoof {
    // What vets the order commands the execution engine takes, before it acts on them: the
    // engine asks it of each submit and modify that it would otherwise pass on to a client, and
    // drops those it denies, as if they had never come. Cancels are never asked about: what
    // reduces risk must always get through. See ExecutionEngine::set_pre_trade_check().
    class PreTradeCheck {
    public:
        virtual ~PreTradeCheck() = default;

        // Whether `order`, made but not yet known to the engine, may be submitted for `owner`.
        [[nodiscard]]
        virtual bool allow_submit(const Order& order, std::string_view owner) = 0;

        // Whether `order`, open, may be asked for `command`'s terms.
        [[nodiscard]]
        virtual bool allow_modify(const Order& order, const ModifyOrder& command) = 0;
    };
}
