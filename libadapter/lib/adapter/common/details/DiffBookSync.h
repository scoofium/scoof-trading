#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace scoof::adapter::details {
    // How a venue numbers a change of its book: the ids of the first and the last update it
    // holds, and, for a venue that says, the last id of the change before it (Binance's futures
    // do, as `pu`; its spot does not, as its changes follow one another without a gap).
    struct DiffIds final {
        std::uint64_t first = 0;
        std::uint64_t last = 0;
        std::optional<std::uint64_t> previous{};
    };

    // Whether the book a venue's changes build is whole, for a venue whose stream sends only the
    // changes, and whose snapshot comes from its REST API, as Binance's does; BookSync is for one
    // that pushes its snapshots on the stream. The changes that come while a snapshot is fetched
    // are kept, and those the snapshot does not hold yet are applied after it; once in sync, each
    // change must follow on from the one before, else the book is out of sync until the next
    // snapshot, which its owner fetches when needs_snapshot() says.
    //
    // A change is taken as following a snapshot as of id L when its last id is past L and,
    // for a venue that numbers the change before, that one ended at L or before it: what is
    // between the two is in the snapshot. Its ids need not be dense: Binance's futures testnet
    // numbers a book's updates with gaps, so that L may fall between two changes, the second not
    // holding L + 1. For a venue that does not, the change must hold L + 1 (its first id at most
    // L + 1): Binance's rule for spot. A change holding L itself is applied too, as its levels
    // are absolute sizes, harmless to apply twice.
    //
    // Of one thread, its owner's.
    template<typename Change>
    class DiffBookSync final {
    public:
        // What the owner does with a change given to change().
        enum class Step: std::uint8_t {
            kept,  // kept for after the snapshot, which is yet to come
            apply, // in sync: applied to the book
            stale, // older than the book already is: nothing to do
            lost,  // one went missing: out of sync until a new snapshot
        };

        // At most `max_kept` changes are kept while a snapshot is fetched; past that the oldest
        // go, which the snapshot, if it comes as late, will find missing.
        explicit DiffBookSync(const std::size_t max_kept = 1000):
            _max_kept(max_kept) {}

        // A change pushed, numbered `ids`.
        Step change(const Change& change, const DiffIds& ids) {
            if (!_synced) {
                _kept.emplace_back(change, ids);
                if (_kept.size() > _max_kept) {
                    _kept.pop_front();
                }
                return Step::kept;
            }
            if (ids.last <= _last) {
                return Step::stale; // sent again, or already in the snapshot
            }
            if (follows(ids)) {
                _first = false;
                _last = ids.last;
                return Step::apply;
            }
            // Kept, as the next snapshot may not hold it yet.
            lose();
            _kept.emplace_back(change, ids);
            return Step::lost;
        }

        // Out of sync, the changes kept forgotten: as when the stream reconnects, or a change
        // did not fit the book.
        void lose() noexcept {
            _synced = false;
            _kept.clear();
        }

        // Out of sync, and no snapshot asked for: the owner should fetch one, and say so with
        // fetching(). Not until a change has come, so that the snapshot is of a book whose
        // changes are flowing.
        [[nodiscard]]
        bool needs_snapshot() const noexcept {
            return !_synced && !_fetching && !_kept.empty();
        }

        void fetching() noexcept {
            _fetching = true;
        }

        // The fetch failed; needs_snapshot() is true again.
        void fetch_failed() noexcept {
            _fetching = false;
        }

        // The snapshot fetched, as of `last_id`: in sync from it, with the changes kept that come
        // after it, to apply after it, in order. Nothing, staying out of sync, if those kept do
        // not follow on from it: the first after it came before it, which is too old, or one
        // between went missing; the owner fetches another.
        [[nodiscard]]
        std::optional<std::vector<Change>> snapshot(const std::uint64_t last_id) {
            _fetching = false;
            std::vector<Change> after;
            _last = last_id;
            _first = true;
            for (auto& [change, ids]: _kept) {
                if (ids.last <= _last) {
                    continue; // in the snapshot already
                }
                if (!follows(ids)) {
                    _kept.clear();
                    return std::nullopt;
                }
                _first = false;
                _last = ids.last;
                after.push_back(std::move(change));
            }
            _kept.clear();
            _synced = true;
            return after;
        }

        [[nodiscard]]
        bool synced() const noexcept {
            return _synced;
        }

        // The last id of the book: of its snapshot, or of the last change applied to it.
        [[nodiscard]]
        std::uint64_t last_id() const noexcept {
            return _last;
        }

    private:
        // Whether a change numbered `ids`, past _last, follows on from the book, as of _last: the
        // first after a snapshot follows one the snapshot holds, or holds the id after it; the
        // others follow the change before.
        [[nodiscard]]
        bool follows(const DiffIds& ids) const noexcept {
            if (_first) {
                return ids.previous ? *ids.previous <= _last : ids.first <= _last + 1;
            }
            return ids.previous ? *ids.previous == _last : ids.first == _last + 1;
        }

        std::size_t _max_kept;
        std::deque<std::pair<Change, DiffIds>> _kept;
        bool _synced = false;
        bool _fetching = false;
        bool _first = false;     // no change applied since the snapshot yet
        std::uint64_t _last = 0; // while synced
    };
}
