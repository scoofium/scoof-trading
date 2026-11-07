#include "model/book/OrderBook.h"

namespace scoof {
    std::expected<void, BookError> OrderBook::apply(const OrderBookDeltas& deltas) {
        if (deltas.instrument_id() != _instrument_id) {
            return std::unexpected(BookError::WrongInstrument);
        }
        if (deltas.price_precision() != _price_precision || deltas.size_precision() != _size_precision) {
            return std::unexpected(BookError::WrongPrecision);
        }
        // A snapshot starts over, as after the venue restarts its numbering.
        if (!deltas.is_snapshot() && deltas.sequence() != 0 && deltas.sequence() <= _sequence) {
            return std::unexpected(BookError::Stale);
        }

        if (deltas.is_snapshot()) {
            clear_levels();
        }
        for (const OrderBookDelta& delta: deltas.deltas()) {
            switch (delta.action()) {
                case BookAction::Add:
                case BookAction::Update:
                    set(delta.side(), delta.price().raw(), delta.size().raw());
                    break;
                case BookAction::Delete:
                    set(delta.side(), delta.price().raw(), 0);
                    break;
                case BookAction::Clear:
                    clear_levels();
                    break;
            }
        }
        if (deltas.is_snapshot() || deltas.sequence() != 0) {
            _sequence = deltas.sequence();
        }
        _ts_venue = deltas.ts_venue();
        ++_updates;
        return {};
    }

    std::vector<BookLevel> OrderBook::depth(const BookSide side, const std::size_t count) const {
        const auto& levels = side_of(side);
        std::vector<BookLevel> out;
        out.reserve(std::min(count, levels.size()));
        for (auto it = levels.rbegin(); it != levels.rend() && out.size() < count; ++it) {
            out.push_back(to_level(*it));
        }
        return out;
    }

    Quantity<> OrderBook::size_at(const BookSide side, const Price<> price) const noexcept {
        if (price.precision() == _price_precision) {
            const auto& levels = side_of(side);
            const auto it = find(levels, side, price.raw());
            if (it != levels.end() && it->price == price.raw()) {
                return Quantity<>(it->size, _size_precision);
            }
        }
        return Quantity<>(0, _size_precision);
    }

    std::optional<Price<>> OrderBook::spread() const noexcept {
        SignedFixedValue spread = 0;
        if (_bids.empty() || _asks.empty() || !details::checked_sub(_asks.back().price, _bids.back().price, spread)) {
            return std::nullopt;
        }
        return Price<>(spread, _price_precision);
    }

    std::optional<Price<>> OrderBook::midpoint() const noexcept {
        SignedFixedValue sum = 0;
        SignedFixedValue mid = 0;
        if (_bids.empty() || _asks.empty() || _price_precision + 1 >= DYNAMIC_PRECISION
            || !details::checked_add(_bids.back().price, _asks.back().price, sum) || !details::checked_mul<SignedFixedValue>(sum, 5, mid)) {
            return std::nullopt;
        }
        return Price<>(mid, static_cast<FixedPrecision>(_price_precision + 1));
    }

    std::optional<QuoteTick> OrderBook::to_quote(const LocalTime ts_local) const noexcept {
        if (_bids.empty() || _asks.empty()) {
            return std::nullopt;
        }
        const Level& bid = _bids.back();
        const Level& ask = _asks.back();
        return QuoteTick::from(_instrument_id, Price<>(bid.price, _price_precision), Price<>(ask.price, _price_precision), Quantity<>(bid.size, _size_precision),
                               Quantity<>(ask.size, _size_precision), _ts_venue, ts_local);
    }

    void OrderBook::set(const BookSide side, const SignedFixedValue price, const FixedValue size) {
        auto& levels = side_of(side);
        const auto it = find(levels, side, price);
        const bool exists = it != levels.end() && it->price == price;
        if (size == 0) {
            if (exists) {
                levels.erase(it);
            }
        } else if (exists) {
            it->size = size;
        } else {
            levels.insert(it, Level{.price = price, .size = size});
        }
    }
}
