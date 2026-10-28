#pragma once

#include <expected>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "protocol/common/ParseError.h"
#include "protocol/redis/EntryFields.h"
#include "protocol/redis/details/Fields.h"

// The model's market data read back from the fields of a Redis stream entry, as Encoders.h
// writes them. Each fails with missing_field when the entry lacks a field it must have, and
// invalid_field when one cannot be read or makes no sense with the others; the error names the
// field. Fields of other names are passed over.
namespace scoof::redis {
    namespace details {
        [[nodiscard]]
        std::expected<TradeTick, protocol::ParseError> decode_trade(const Found<TRADE_FIELDS.size()>& found);

        [[nodiscard]]
        std::expected<QuoteTick, protocol::ParseError> decode_quote(const Found<QUOTE_FIELDS.size()>& found);

        [[nodiscard]]
        std::expected<Bar, protocol::ParseError> decode_bar(const Found<BAR_FIELDS.size()>& found, const BarType& bar_type);

        [[nodiscard]]
        std::expected<FundingRate, protocol::ParseError> decode_funding(const Found<FUNDING_FIELDS.size()>& found);

        [[nodiscard]]
        std::expected<OrderBookDeltas, protocol::ParseError> decode_book(const Found<BOOK_FIELDS.size()>& found);
    }

    template<EntryFields F>
    [[nodiscard]]
    std::expected<TradeTick, protocol::ParseError> decode_trade(const F& fields) {
        return details::decode_trade(details::gather(fields, details::TRADE_FIELDS));
    }

    template<EntryFields F>
    [[nodiscard]]
    std::expected<QuoteTick, protocol::ParseError> decode_quote(const F& fields) {
        return details::decode_quote(details::gather(fields, details::QUOTE_FIELDS));
    }

    // A bar refers to its BarType rather than holding one, so the caller gives the type the
    // stream is of, which must outlive the bar; an entry of another type is invalid.
    template<EntryFields F>
    [[nodiscard]]
    std::expected<Bar, protocol::ParseError> decode_bar(const F& fields, const BarType& bar_type) {
        return details::decode_bar(details::gather(fields, details::BAR_FIELDS), bar_type);
    }

    template<EntryFields F>
    [[nodiscard]]
    std::expected<FundingRate, protocol::ParseError> decode_funding(const F& fields) {
        return details::decode_funding(details::gather(fields, details::FUNDING_FIELDS));
    }

    template<EntryFields F>
    [[nodiscard]]
    std::expected<OrderBookDeltas, protocol::ParseError> decode_book(const F& fields) {
        return details::decode_book(details::gather(fields, details::BOOK_FIELDS));
    }
}
