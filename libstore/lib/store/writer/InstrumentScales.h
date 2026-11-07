#pragma once

#include <type_traits>

#include "model/bar/Bar.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/liquidation/Liquidation.h"
#include "model/schema/Schema.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/decimal/FixedValue.h"
#include "tools/str/CString.h"
#include "tools/str/CStringMap.h"

namespace scoof::store {
    // The most digits after the point a DECIMAL column of the writer's holds: a rate's scale,
    // as rates are fractions, and venues give them to as many digits as they like.
    inline constexpr FixedPrecision RATE_SCALE = 18;

    // The scales of `T`'s decimal columns, for ParquetWriterOptions::scales, from `instrument`'s
    // precisions: what a file of a long recording needs, as its first row group may have none
    // of a price's last digits, and a value finer than its column's scale fails the file.
    template<typename T>
    [[nodiscard]]
    CStringMap<FixedPrecision> instrument_scales(const InstrumentSpec& instrument) {
        const auto price = instrument.price_precision();
        const auto size = instrument.size_precision();
        CStringMap<FixedPrecision> out;
        const auto put = [&](const std::string_view field, const FixedPrecision scale) { out.try_emplace(CString<>(field), scale); };
        if constexpr (std::is_same_v<T, TradeTick>) {
            put(field_name<TradeTick>("price"), price);
            put(field_name<TradeTick>("size"), size);
        } else if constexpr (std::is_same_v<T, QuoteTick>) {
            put(field_name<QuoteTick>("bid"), price);
            put(field_name<QuoteTick>("ask"), price);
            put(field_name<QuoteTick>("bid_size"), size);
            put(field_name<QuoteTick>("ask_size"), size);
        } else if constexpr (std::is_same_v<T, Bar>) {
            put(field_name<Bar>("open"), price);
            put(field_name<Bar>("high"), price);
            put(field_name<Bar>("low"), price);
            put(field_name<Bar>("close"), price);
            put(field_name<Bar>("volume"), size);
        } else if constexpr (std::is_same_v<T, FundingRate>) {
            put(field_name<FundingRate>("rate"), RATE_SCALE);
            put(field_name<FundingRate>("mark_price"), price);
        } else if constexpr (std::is_same_v<T, Liquidation>) {
            put(field_name<Liquidation>("price"), price);
            put(field_name<Liquidation>("size"), size);
        } else {
            static_assert(sizeof(T) == 0, "a type whose decimal columns' scales are not known: name them in the options");
        }
        return out;
    }
}
