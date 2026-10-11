#pragma once

#include <variant>

#include "DataTraits.h"
#include "data/SubscribeData.h"
#include "data/UnsubscribeData.h"

namespace scoof {
    // What a data engine is asked to do with a stream.
    template<MarketData... Ts>
    using DataCommand = std::variant<SubscribeData<Ts...>, UnsubscribeData<Ts...>>;
}
