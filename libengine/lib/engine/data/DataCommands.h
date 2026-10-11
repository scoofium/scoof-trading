#pragma once

#include <variant>

#include "engine/data/SubscribeData.h"
#include "engine/data/UnsubscribeData.h"
#include "model/DataTraits.h"

namespace scoof {
    // What a data engine is asked to do with a stream.
    template<MarketData... Ts>
    using DataCommand = std::variant<SubscribeData<Ts...>, UnsubscribeData<Ts...>>;
}
