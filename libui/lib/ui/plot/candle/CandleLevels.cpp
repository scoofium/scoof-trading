#include "ui/plot/candle/CandleLevels.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace scoof::ui {
    CandleLevels::CandleLevels(CandleColumns candles) {
        _levels.push_back(std::move(candles));
        for (const double span: level_spans(_levels.front().span())) {
            if (_levels.back().size() <= 1) {
                break;
            }
            _levels.push_back(merge(_levels.front(), span));
        }
    }

    std::vector<double> CandleLevels::level_spans(const double span) {
        std::vector<double> out;
        if (!(span > 0.0)) {
            return out;
        }
        double last = span;
        for (const double next: SPANS) {
            const double multiple = next / span;
            if (next <= span || multiple != std::floor(multiple)) {
                continue;
            }
            while (next > last * 10.0) {
                last *= 2.0;
                out.push_back(last);
            }
            out.push_back(next);
            last = next;
        }
        return out;
    }

    const CandleColumns& CandleLevels::level_for(const double seconds_per_pixel, const double min_pixels) const noexcept {
        for (const CandleColumns& level: _levels) {
            if (level.span() >= seconds_per_pixel * min_pixels) {
                return level;
            }
        }
        return _levels.back();
    }

    CandleColumns CandleLevels::merge(const CandleColumns& candles, const double span) {
        // Of weeks, from the first Monday after the epoch, a Thursday.
        const double origin = std::fmod(span, WEEK) == 0.0 ? 4 * 86400.0 : 0.0;
        CandleColumns merged(span);
        const std::size_t count = candles.size();
        std::size_t i = 0;
        while (i < count) {
            const double start = origin + std::floor((candles.time()[i] - origin) / span) * span;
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
