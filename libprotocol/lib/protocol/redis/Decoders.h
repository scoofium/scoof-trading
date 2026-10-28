#pragma once

#include <expected>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/book/OrderBookDeltas.h"
#include "model/schema/Schema.h"
#include "protocol/common/ParseError.h"
#include "protocol/redis/EntryFields.h"
#include "protocol/redis/details/Fields.h"
#include "protocol/redis/details/SchemaText.h"

// The model's values read back from the fields of a Redis entry, as Encoders.h writes them. Each
// fails with missing_field when the entry lacks a field it must have, and invalid_field when one
// cannot be read or makes no sense with the others; the error names the field, the first at
// fault in the order of the fields. Fields of other names are passed over.
namespace scoof::redis {
    namespace details {
        [[nodiscard]]
        std::expected<Bar, protocol::ParseError> decode_bar(const Found<BAR_FIELDS.size()>& found, const BarType& bar_type);

        [[nodiscard]]
        std::expected<OrderBookDeltas, protocol::ParseError> decode_book(const Found<BOOK_FIELDS.size()>& found);
    }

    // A type its model Schema can build: TradeTick, QuoteTick and FundingRate. OrderFilled has
    // none, and is only written.
    template<MadeFromFields T, EntryFields F>
    [[nodiscard]]
    std::expected<T, protocol::ParseError> decode(const F& fields) {
        static constexpr auto names = field_names<T>();
        return details::read_fields<T>(details::gather(fields, names));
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
    std::expected<OrderBookDeltas, protocol::ParseError> decode_book(const F& fields) {
        return details::decode_book(details::gather(fields, details::BOOK_FIELDS));
    }
}
