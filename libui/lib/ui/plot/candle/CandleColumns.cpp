#include "ui/plot/candle/CandleColumns.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iterator>

namespace scoof::ui {
    CandleColumns::CandleColumns(const double span):
        _span(span) {
        assert(span > 0.0 && std::isfinite(span));
    }

    bool CandleColumns::add(const Candle& candle) {
        const bool finite = std::isfinite(candle.time) && std::isfinite(candle.open) && std::isfinite(candle.high) && std::isfinite(candle.low) && std::isfinite(candle.close) &&
                            std::isfinite(candle.volume);
        if (!finite || candle.volume < 0.0) {
            return false;
        }
        if (candle.high < std::max({candle.open, candle.close, candle.low}) || candle.low > std::min(candle.open, candle.close)) {
            return false;
        }
        if (!_time.empty() && candle.time < _time.back() + _span) {
            return false;
        }
        append(candle);
        return true;
    }

    void CandleColumns::append(const Candle& candle) {
        _time.push_back(candle.time);
        _open.push_back(candle.open);
        _high.push_back(candle.high);
        _low.push_back(candle.low);
        _close.push_back(candle.close);
        _volume.push_back(candle.volume);
    }

    void CandleColumns::reserve(const std::size_t candles) {
        for (std::vector<double>* column: {&_time, &_open, &_high, &_low, &_close, &_volume}) {
            column->reserve(candles);
        }
    }

    Candle CandleColumns::at(const std::size_t index) const {
        return Candle{.time = _time[index], .open = _open[index], .high = _high[index], .low = _low[index], .close = _close[index], .volume = _volume[index]};
    }

    CandleColumns::Range CandleColumns::overlapping(const double from, const double to) const noexcept {
        if (!(from < to)) {
            return {};
        }
        // The first that closes after `from`, and the first that opens at `to` or after.
        const auto first = std::ranges::upper_bound(_time, from - _span);
        const auto last = std::lower_bound(first, _time.end(), to);
        return Range{.begin = static_cast<std::size_t>(std::distance(_time.begin(), first)), .end = static_cast<std::size_t>(std::distance(_time.begin(), last))};
    }

    std::optional<CandleColumns::Extremes> CandleColumns::extremes(const Range range) const noexcept {
        const std::size_t end = std::min(range.end, size());
        if (range.begin >= end) {
            return std::nullopt;
        }
        Extremes out{.low = _low[range.begin], .high = _high[range.begin], .volume = _volume[range.begin]};
        for (std::size_t i = range.begin + 1; i < end; ++i) {
            out.low = std::min(out.low, _low[i]);
            out.high = std::max(out.high, _high[i]);
            out.volume = std::max(out.volume, _volume[i]);
        }
        return out;
    }

    std::optional<std::size_t> CandleColumns::holding(const double time) const noexcept {
        const auto after = std::ranges::upper_bound(_time, time);
        if (after == _time.begin()) {
            return std::nullopt;
        }
        const auto index = static_cast<std::size_t>(std::distance(_time.begin(), after)) - 1;
        if (time >= _time[index] + _span) {
            return std::nullopt; // in a gap
        }
        return index;
    }
}
