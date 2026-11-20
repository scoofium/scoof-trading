#pragma once

#include <string>
#include <vector>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/msg/InstrumentInfo.h"

namespace scoof::bybit {
    // One page of instruments. Spot answers with all of them at once; the other categories page,
    // and the next page is requested with next_page_cursor, see instruments_info_target().
    struct InstrumentsPage final {
        Category category = Category::Linear;
        std::vector<InstrumentInfo> instruments;
        std::string next_page_cursor; // empty on the last page
    };
}
