#pragma once

#include <boost/json.hpp>

#include "algo/Candles.h"

namespace core::okx {
    class OkxCandlesExtractor final {
    public:
        static algo::Candles extract(std::string_view message) noexcept;
    };
}