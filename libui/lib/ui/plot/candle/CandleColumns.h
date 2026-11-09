#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "ui/plot/candle/Candle.h"

namespace scoof::ui {
    class CandleLevels;

    // Candles of one span, a column of each of their values, as ImPlot takes data, in the
    // order of their times: each opens no earlier than the one before closes, with gaps where
    // there were none. Only candles that could be are taken, so that what draws them need
    // not check them.
    class CandleColumns final {
    public:
        // Candles that open in [begin, end), by their positions.
        struct Range final {
            std::size_t begin = 0;
            std::size_t end = 0;

            [[nodiscard]]
            std::size_t size() const noexcept {
                return end - begin;
            }

            [[nodiscard]]
            bool empty() const noexcept {
                return begin == end;
            }

            friend bool operator==(const Range&, const Range&) = default;
        };

        // The extremes of a range of candles: what a chart of them scales its axes to.
        struct Extremes final {
            double low = 0.0;
            double high = 0.0;
            double volume = 0.0; // the most of any one candle

            friend bool operator==(const Extremes&, const Extremes&) = default;
        };

        // Of candles that each span `span` seconds, which must be above zero.
        explicit CandleColumns(double span);

        // Adds `candle` after the others: false, and nothing added, unless its values are
        // finite, its high and low bound its open and close, its volume is not below zero,
        // and it opens once the last closes.
        [[nodiscard]]
        bool add(const Candle& candle);

        void reserve(std::size_t candles);

        // The seconds each candle spans.
        [[nodiscard]]
        double span() const noexcept {
            return _span;
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _time.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _time.empty();
        }

        [[nodiscard]]
        Candle at(std::size_t index) const;

        [[nodiscard]] std::span<const double> time() const noexcept { return _time; }
        [[nodiscard]] std::span<const double> open() const noexcept { return _open; }
        [[nodiscard]] std::span<const double> high() const noexcept { return _high; }
        [[nodiscard]] std::span<const double> low() const noexcept { return _low; }
        [[nodiscard]] std::span<const double> close() const noexcept { return _close; }
        [[nodiscard]] std::span<const double> volume() const noexcept { return _volume; }

        // The candles any of whose span is within [from, to): those a chart of that range shows.
        [[nodiscard]]
        Range overlapping(double from, double to) const noexcept;

        // The lowest low, the highest high and the most volume of the candles of `range`;
        // nothing of none.
        [[nodiscard]]
        std::optional<Extremes> extremes(Range range) const noexcept;

        // The candle whose span holds `time`, if there is one.
        [[nodiscard]]
        std::optional<std::size_t> holding(double time) const noexcept;

    private:
        friend class CandleLevels;

        // Adds a candle known to be one add() would take.
        void append(const Candle& candle);

        double _span;
        std::vector<double> _time;
        std::vector<double> _open;
        std::vector<double> _high;
        std::vector<double> _low;
        std::vector<double> _close;
        std::vector<double> _volume;
    };
}
