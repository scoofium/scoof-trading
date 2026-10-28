#pragma once

#include <functional>
#include <optional>

#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"

namespace scoof {
    // The price an instrument is taken to trade at, to value orders that have none and to bound
    // the prices of those that have, or to price what a balance holds: the last mid or trade,
    // say. Nothing when none is known.
    using ReferencePrices = std::function<std::optional<Price<>>(const InstrumentId& instrument)>;
}
