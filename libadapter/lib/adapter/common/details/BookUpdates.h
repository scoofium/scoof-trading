#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "adapter/common/details/Decimals.h"
#include "adapter/common/details/FeedDelivery.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof::adapter::details {
    // Whether the book a venue's pushes build is whole: since its last snapshot, with no
    // update missed. A book out of sync is subscribed to again, for a new snapshot.
    class BookSync final {
    public:
        // A snapshot at `sequence`: the book is whole from it.
        void snapshot(const std::uint64_t sequence) noexcept {
            _synced = true;
            _sequence = sequence;
        }

        // Whether an update at `sequence` follows on from the last: synced, past the last
        // sequence, and, for a venue that numbers the update before (`previous`), right after
        // it. True records it as the last.
        [[nodiscard]]
        bool update(const std::optional<std::uint64_t> previous, const std::uint64_t sequence) noexcept {
            if (!_synced || sequence <= _sequence || (previous && *previous != _sequence)) {
                return false;
            }
            _sequence = sequence;
            return true;
        }

        // Out of sync until the next snapshot.
        void lose() noexcept {
            _synced = false;
        }

        [[nodiscard]]
        bool synced() const noexcept {
            return _synced;
        }

    private:
        bool _synced = false;
        std::uint64_t _sequence = 0;
    };

    // The changes a venue's push makes to the book of `spec`: its `bids` and `asks`, levels of
    // a decimal `price` and `size`, all of them in a snapshot, the changed ones, a size of zero
    // deleting, in an update. `size_of(spec, decimal)` sizes a level as the model does. Nothing
    // if a level does not fit the instrument.
    template<typename Level, typename SizeOf>
    [[nodiscard]]
    std::optional<OrderBookDeltas> to_book_deltas(const InstrumentSpec& spec, const std::vector<Level>& bids, const std::vector<Level>& asks,
                                                  const bool snapshot, const std::uint64_t sequence, const VenueTime ts_venue,
                                                  const LocalTime ts_local, SizeOf&& size_of) {
        std::vector<OrderBookDelta> deltas;
        deltas.reserve(bids.size() + asks.size());
        const auto add = [&](const BookSide side, const std::span<const Level> levels) {
            for (const Level& level: levels) {
                const auto at = details::price(spec, level.price);
                if (!at) {
                    return false;
                }
                if (level.size.raw() == 0) {
                    deltas.push_back(OrderBookDelta::remove(side, *at));
                    continue;
                }
                const std::optional<Quantity> size = size_of(spec, level.size);
                if (!size) {
                    return false;
                }
                deltas.push_back(snapshot ? OrderBookDelta::add(side, *at, *size) : OrderBookDelta::update(side, *at, *size));
            }
            return true;
        };
        if (!add(BookSide::Bid, bids) || !add(BookSide::Ask, asks)) {
            return std::nullopt;
        }
        return OrderBookDeltas::from(spec.id(), spec.price_precision(), spec.size_precision(), std::move(deltas), snapshot, sequence, ts_venue, ts_local);
    }

    // Hands on a push of the book `sync` keeps, of a venue that pushes its books' snapshots on
    // the stream: a `snapshot`, or an update at `sequence`, after `previous` for a venue that
    // numbers the update before. `make_deltas()` converts it, nothing if it does not fit the
    // instrument; `resync()` asks the venue for a new snapshot, by subscribing to the book again.
    //
    // An update that does not follow on, or that the book cannot take, leaves it out of sync: a
    // new snapshot is asked for, once, and the updates until it are dropped. A snapshot it cannot
    // take leaves it out of sync too, but asks for none, as the venue would send the same one
    // again: the book waits for the next the stream brings, as on reconnecting. False when the
    // book is out of sync after the push, so that the rest of it is not applied.
    template<typename MakeDeltas, typename Resync>
    [[nodiscard]]
    bool apply_pushed_book(BookSync& sync, const bool snapshot, const std::optional<std::uint64_t> previous, const std::uint64_t sequence,
                           MakeDeltas&& make_deltas, Resync&& resync, const std::function<void(const OrderBookDeltas&)>& on_book, MarketFeedStats& stats) {
        if (snapshot) {
            sync.snapshot(sequence);
        } else if (!sync.update(previous, sequence)) {
            if (sync.synced()) {
                sync.lose();
                ++stats.book_resyncs;
                resync();
            }
            return false;
        }
        const std::optional<OrderBookDeltas> deltas = make_deltas();
        if (!deltas) {
            sync.lose();
            if (!snapshot) {
                ++stats.book_resyncs;
                resync();
            }
        }
        deliver(deltas, on_book, stats.books, stats);
        return deltas.has_value();
    }
}
