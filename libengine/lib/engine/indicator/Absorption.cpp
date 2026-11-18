#include "engine/indicator/Absorption.h"

#include <algorithm>

#include "model/tick/AggressorSide.h"

namespace scoof::indicator {
    void Absorption::update(const FlowEvent& event) noexcept {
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

    void Absorption::reset() noexcept {
        _bid.clear();
        _ask.clear();
        _ready = false;
        _value = AbsorptionValue{};
    }

    Absorption::Side* Absorption::met_by(const FlowEvent& trade) noexcept {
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

    Absorption::Side::Side(const std::size_t capacity):
        _hits(std::max<std::size_t>(capacity, 1)) {}

    void Absorption::Side::quote(const Price price, const double size) noexcept {
        if (!_standing || price != _level) {
            _level = price;
            _standing = true;
            forget();
        }
        _size = size;
    }

    void Absorption::Side::hit(const VenueTime ts, const double size) noexcept {
        if (_count == _hits.size()) {
            drop_oldest();
        }
        _hits[(_first + _count) % _hits.size()] = Hit{.ts = ts, .size = size, .shown = _size};
        ++_count;
        _absorbed += size;
    }

    void Absorption::Side::expire(const VenueTime cutoff) noexcept {
        while (_count != 0 && _hits[_first].ts < cutoff) {
            drop_oldest();
        }
    }

    AbsorptionSide Absorption::Side::told() const noexcept {
        if (!_standing) {
            return AbsorptionSide{};
        }
        const double shown = _count != 0 ? _hits[_first].shown : _size;
        // What the level lost of what it showed, the rest of what traded it kept.
        const double lost = std::max(0.0, shown - _size);
        return AbsorptionSide{.level = _level, .shown = shown, .absorbed = _absorbed, .refilled = std::clamp(_absorbed - lost, 0.0, _absorbed)};
    }

    void Absorption::Side::clear() noexcept {
        _standing = false;
        _size = 0.0;
        forget();
    }

    void Absorption::Side::drop_oldest() noexcept {
        _absorbed -= _hits[_first].size;
        _first = (_first + 1) % _hits.size();
        --_count;
        if (_count == 0) {
            _absorbed = 0.0; // exactly, whatever the sums rounded to
        }
    }
}
