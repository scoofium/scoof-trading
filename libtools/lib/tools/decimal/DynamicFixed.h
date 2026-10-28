#pragma once

#include <type_traits>

#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // Whether `V` is a Fixed of a precision known only at run time, which each value carries, as
    // the model's Price<>, Quantity<>, Rate<> and Money<> are; with its raw representation.
    template<typename V>
    struct DynamicFixedTraits: std::false_type {};

    template<FixedRep Raw, typename Tag>
    struct DynamicFixedTraits<Fixed<DYNAMIC_PRECISION, Raw, Tag>>: std::true_type {
        using Rep = Raw;
    };

    template<typename V>
    concept DynamicFixed = DynamicFixedTraits<V>::value;
}
