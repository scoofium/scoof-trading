#pragma once

#include <expected>
#include <string>
#include <vector>

#include "connect/redis/codec/Absent.h"
#include "connect/redis/codec/EntryFields.h"
#include "connect/redis/codec/details/Gather.h"
#include "connect/redis/codec/details/SchemaText.h"
#include "model/schema/Schema.h"
#include "tools/protocol/ParseError.h"

// The model's values as the fields of a Redis entry, a stream's or a hash's, and back: those of
// every type with a model Schema (TradeTick, QuoteTick, Bar, OrderBookDeltas, FundingRate,
// OrderFilled, MarkedPosition), field by field, under their fields' names, in their order. Every
// value is text, as redis-cli shows it, as details/TextValues.h says.
namespace scoof::redis {
    // Appends `item`'s fields, names and values one after the other, to `out`, so that `out` may
    // already hold what comes before them in a command: XADD's key and the entry's ID, say. An
    // optional field without a value is left out, or written as "", as `absent` says: "" for a
    // hash written over its earlier values.
    template<HasSchema T>
    void encode(const T& item, std::vector<std::string>& out, const Absent absent = Absent::omit) {
        details::write_fields(item, absent, out);
    }

    // `value` as encode() writes a field of its kind: for names and values that are no record
    // of a type, as what a strategy shows, so that they read as the records do.
    template<typename V>
    [[nodiscard]]
    std::string field_text(const V& value) {
        return details::text_of(value);
    }

    // The `T` of `fields`, as encode() wrote it, for a type its Schema can build: all but
    // OrderFilled and MarkedPosition, which are only written. `context` is what make() takes
    // before the fields' values: for a Bar, the BarType it is of, which must outlive it.
    //
    // Fails with missing_field when the entry lacks a field it must have, and invalid_field when
    // one cannot be read, or makes no sense with the others; the error names the field, the
    // first at fault in the order of the fields. Fields of other names are passed over, and
    // optional fields left out or "" have no value.
    template<MadeFromFields T, EntryFields F, typename... Context>
    [[nodiscard]]
    std::expected<T, protocol::ParseError> decode(const F& fields, const Context&... context) {
        static constexpr auto names = field_names<T>();
        return details::read_fields<T>(details::gather(fields, names), context...);
    }
}
