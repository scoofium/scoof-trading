#pragma once

#include <chrono>
#include <cstddef>
#include <vector>

#include "engine/indicator/AbsorptionSide.h"
#include "engine/indicator/AbsorptionValue.h"
#include "engine/indicator/FlowEvent.h"
#include "engine/indicator/Indicator.h"
#include "model/domain/Price.h"
#include "model/domain/Timestamp.h"

namespace scoof::indicator {
    // Absorption: aggressive orders trading into the best level of a book that does not give
    // way. For each side it tells, of the last `window`, how much traded at the best price
    // while that price stayed the best, and how much of it the level did not lose from what it
    // displayed: liquidity put back as it was taken, or that was never shown.
    //
    // It is given the trades and the tops of the book of one instrument as FlowEvents, in the
    // order they happened: a strategy feeds it from on_trade() and on_quote(), with
    // input::flow(). A trade counts at a side when it is at that side's best price and its
    // aggressor is the other side's: a seller's at the bid, a buyer's at the ask; one of no
    // aggressor is taken by where it traded. When a side's best price changes, the level gave
    // way or was bettered, and that side starts over.
    //
    // What a level displayed is the size of the last quote before the trade, so it needs
    // quotes at least as often as the book changes at its top; ready() once it has had one.
    // Time is the events' own, so it tells the same live and in a backtest.
    //
    // At most `capacity` trades a side are kept: with more than that in a window, the oldest
    // go early. Updates allocate nothing.
    class Absorption final {
    public:
        using Input = FlowEvent;
        using Output = AbsorptionValue;

        explicit Absorption(const std::chrono::milliseconds window, const std::size_t capacity = 1024):
            _window(window),
            _bid(capacity),
            _ask(capacity) {}

        void update(const FlowEvent& event) noexcept;

        void reset() noexcept;

        // From the first quote on.
        [[nodiscard]]
        bool ready() const noexcept {
            return _ready;
        }

        [[nodiscard]]
        const AbsorptionValue& value() const noexcept {
            return _value;
        }

        [[nodiscard]]
        std::chrono::milliseconds window() const noexcept {
            return _window;
        }

    private:
        // A trade into a side's best level, and what the level displayed before it.
        struct Hit final {
            VenueTime ts{};
            double size = 0.0;
            double shown = 0.0;
        };

        // One side of the book: its best level, and the trades into it, oldest first, in a ring.
        class Side final {
        public:
            explicit Side(std::size_t capacity);

            void quote(Price price, double size) noexcept;

            [[nodiscard]]
            bool at(const Price price) const noexcept {
                return _standing && price == _level;
            }

            void hit(VenueTime ts, double size) noexcept;

            // Forgets the trades before `cutoff`.
            void expire(VenueTime cutoff) noexcept;

            [[nodiscard]]
            AbsorptionSide told() const noexcept;

            void clear() noexcept;

        private:
            void forget() noexcept {
                _first = 0;
                _count = 0;
                _absorbed = 0.0;
            }

            void drop_oldest() noexcept;

            std::vector<Hit> _hits; // a ring, sized when made
            std::size_t _first = 0;
            std::size_t _count = 0;
            double _absorbed = 0.0; // the sum of the sizes kept
            Price _level{0, 0};
            double _size = 0.0; // displayed at the level, as the last quote told
            bool _standing = false;
        };

        // The side a trade trades into, if it is at that side's best price: the bid for a
        // seller's, the ask for a buyer's, either for one of no aggressor.
        [[nodiscard]]
        Side* met_by(const FlowEvent& trade) noexcept;

        std::chrono::milliseconds _window;
        Side _bid;
        Side _ask;
        bool _ready = false;
        AbsorptionValue _value{};
    };

    static_assert(Indicator<Absorption>);
}
