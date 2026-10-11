#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <vector>

#include "engine/indicator/AbsorptionSide.h"
#include "engine/indicator/AbsorptionValue.h"
#include "engine/indicator/FlowEvent.h"
#include "engine/indicator/Indicator.h"
#include "model/domain/Price.h"
#include "model/tick/AggressorSide.h"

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

        void update(const FlowEvent& event) noexcept {
            if (event.kind == FlowEvent::Kind::Quote) {
                _bid.quote(event.bid, event.bid_size);
                _ask.quote(event.ask, event.ask_size);
                _ready = true;
            } else if (_ready) {
                if (Side* side = met_by(event)) {
                    side->hit(event.ts, event.size);
                }
            }
            if (_ready) {
                _bid.expire(event.ts - _window);
                _ask.expire(event.ts - _window);
                _value = AbsorptionValue{.bid = _bid.told(), .ask = _ask.told()};
            }
        }

        void reset() noexcept {
            _bid.clear();
            _ask.clear();
            _ready = false;
            _value = AbsorptionValue{};
        }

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
            std::chrono::milliseconds ts{};
            double size = 0.0;
            double shown = 0.0;
        };

        // One side of the book: its best level, and the trades into it, oldest first, in a ring.
        class Side final {
        public:
            explicit Side(const std::size_t capacity):
                _hits(std::max<std::size_t>(capacity, 1)) {}

            void quote(const Price<> price, const double size) noexcept {
                if (!_standing || price != _level) {
                    _level = price;
                    _standing = true;
                    forget();
                }
                _size = size;
            }

            [[nodiscard]]
            bool at(const Price<> price) const noexcept {
                return _standing && price == _level;
            }

            void hit(const std::chrono::milliseconds ts, const double size) noexcept {
                if (_count == _hits.size()) {
                    drop_oldest();
                }
                _hits[(_first + _count) % _hits.size()] = Hit{.ts = ts, .size = size, .shown = _size};
                ++_count;
                _absorbed += size;
            }

            // Forgets the trades before `cutoff`.
            void expire(const std::chrono::milliseconds cutoff) noexcept {
                while (_count != 0 && _hits[_first].ts < cutoff) {
                    drop_oldest();
                }
            }

            [[nodiscard]]
            AbsorptionSide told() const noexcept {
                if (!_standing) {
                    return AbsorptionSide{};
                }
                const double shown = _count != 0 ? _hits[_first].shown : _size;
                // What the level lost of what it showed, the rest of what traded it kept.
                const double lost = std::max(0.0, shown - _size);
                return AbsorptionSide{.level = _level, .shown = shown, .absorbed = _absorbed, .refilled = std::clamp(_absorbed - lost, 0.0, _absorbed)};
            }

            void clear() noexcept {
                _standing = false;
                _size = 0.0;
                forget();
            }

        private:
            void forget() noexcept {
                _first = 0;
                _count = 0;
                _absorbed = 0.0;
            }

            void drop_oldest() noexcept {
                _absorbed -= _hits[_first].size;
                _first = (_first + 1) % _hits.size();
                --_count;
                if (_count == 0) {
                    _absorbed = 0.0; // exactly, whatever the sums rounded to
                }
            }

            std::vector<Hit> _hits; // a ring, sized when made
            std::size_t _first = 0;
            std::size_t _count = 0;
            double _absorbed = 0.0; // the sum of the sizes kept
            Price<> _level{0, 0};
            double _size = 0.0; // displayed at the level, as the last quote told
            bool _standing = false;
        };

        // The side a trade trades into, if it is at that side's best price: the bid for a
        // seller's, the ask for a buyer's, either for one of no aggressor.
        [[nodiscard]]
        Side* met_by(const FlowEvent& trade) noexcept {
            const bool sells = trade.aggressor != AggressorSide::Buyer;
            const bool buys = trade.aggressor != AggressorSide::Seller;
            if (sells && _bid.at(trade.price)) {
                return &_bid;
            }
            if (buys && _ask.at(trade.price)) {
                return &_ask;
            }
            return nullptr;
        }

        std::chrono::milliseconds _window;
        Side _bid;
        Side _ask;
        bool _ready = false;
        AbsorptionValue _value{};
    };

    static_assert(Indicator<Absorption>);
}
