#pragma once

// Internal to the parser: reads one item of a channel's "data" from its JSON.
//
// Readers ask for fields in the order OKX writes them, which makes each lookup find its field
// at the Object's cursor; see Object.

#include "adapter/common/protocol/details/JsonFields.h"
#include "adapter/okx/protocol/msg/Message.h"
#include "tools/protocol/NamedEnum.h"
#include "tools/protocol/ParseError.h"

namespace scoof::okx::details {
    namespace dom = simdjson::dom;
    using protocol::ParseErrc;
    using protocol::parse;
    using protocol::details::Fields;
    using protocol::details::Object;

    // The "arg" of a push or an event.
    [[nodiscard]]
    ChannelArg read_arg(Fields& fields, Object& arg);

    // Public and business channels.
    void read_ticker(Fields& fields, Object& item, Ticker& out);
    void read_trade(Fields& fields, Object& item, Trade& out);
    void read_book(Fields& fields, Object& item, Book& out);
    void read_funding_rate(Fields& fields, Object& item, FundingRate& out);
    void read_liquidation_order(Fields& fields, Object& item, LiquidationOrder& out);
    // A candle is an array, not an object.
    void read_candle(Fields& fields, dom::element item, Candle& out);

    // Private channels.
    void read_order(Fields& fields, Object& item, Order& out);
    void read_account(Fields& fields, Object& item, Account& out);
    void read_position(Fields& fields, Object& item, Position& out);
}
