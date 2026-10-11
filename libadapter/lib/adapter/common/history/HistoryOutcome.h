#pragma once

#include <expected>
#include <functional>
#include <vector>

#include "adapter/common/history/HistoryError.h"

namespace scoof::adapter {
    // A history request's data, oldest first, or why there is none.
    template<typename T>
    using HistoryOutcome = std::expected<std::vector<T>, HistoryError>;

    template<typename T>
    using HistoryDone = std::move_only_function<void(HistoryOutcome<T>)>;
}
