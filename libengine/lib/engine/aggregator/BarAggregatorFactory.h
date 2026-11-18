#pragma once

#include <memory>

// The aggregators it makes, which their users tell apart: InternalBars its time bars.
#include "engine/aggregator/BarAggregator.h"
#include "engine/aggregator/TickBarAggregator.h"
#include "engine/aggregator/TimeBarAggregator.h"
#include "engine/aggregator/TimeBarOptions.h"
#include "engine/aggregator/ValueBarAggregator.h"
#include "engine/aggregator/VolumeBarAggregator.h"
#include "model/bar/BarType.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // The aggregator for `bar_type`, building bars at the instrument's price and size
    // precisions. Null if the bar type is not Internal, as bars built here are, or its step is
    // too large to count at those precisions.
    [[nodiscard]]
    std::unique_ptr<BarAggregator> make_bar_aggregator(const BarType& bar_type, FixedPrecision price_precision, FixedPrecision size_precision, BarHandler handler, TimeBarOptions options = {});
}
