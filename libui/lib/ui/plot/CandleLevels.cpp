#include "ui/plot/CandleLevels.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace scoof::ui {
    CandleLevels::CandleLevels(CandleColumns candles) {
        _levels.push_back(std::move(candles));
        for (std::size_t i = 1; i < FACTORS.size() && _levels.back().size() > 1; ++i) {
            _levels.push_back(merge(_levels.front(), FACTORS[i]));
        }
    }

    const CandleColumns& CandleLevels::level_for(const double seconds_per_pixel, const double min_pixels) const noexcept {
        for (const CandleColumns& level: _levels) {
            if (level.span() >= seconds_per_pixel * min_pixels) {
                return level;
            }
        }
        return _levels.back();
    }

    CandleColumns CandleLevels::merge(const CandleColumns& candles, const std::size_t factor) {
        const double span = candles.span() * static_cast<double>(factor);
        CandleColumns merged(span);
        const std::size_t count = candles.size();
        std::size_t i = 0;
        while (i < count) {
            const double start = std::floor(candles.time()[i] / span) * span;
            Candle candle{.time = start, .open = candles.open()[i], .high = candles.high()[i], .low = candles.low()[i], .close = candles.close()[i], .volume = 0.0};
            for (; i < count && candles.time()[i] < start + span; ++i) {
                candle.high = std::max(candle.high, candles.high()[i]);
                candle.low = std::min(candle.low, candles.low()[i]);
                candle.close = candles.close()[i];
                candle.volume += candles.volume()[i];
            }
            merged.append(candle);
        }
        return merged;
    }
}
