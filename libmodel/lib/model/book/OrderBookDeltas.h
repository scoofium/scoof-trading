#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "model/DataTraits.h"
#include "model/Message.h"
#include "model/book/BookAction.h"
#include "model/book/OrderBookDelta.h"
#include "model/domain/InstrumentId.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // The changes one update from a venue makes to an instrument's order book, to be applied
    // together, so that no one sees the book half changed. A snapshot replaces the book: it is
    // applied to an empty one.
    //
    // `sequence` is the venue's number for the update, increasing with each, or 0 when it has
    // none; an OrderBook refuses an update older than the last it applied.
    class OrderBookDeltas final: public Message {
    public:
        // Nothing unless every add and update has a price at `price_precision` and a size at
        // `size_precision`, and every delete a price at `price_precision`.
        [[nodiscard]]
        static std::optional<OrderBookDeltas> from(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision size_precision,
                                                   std::vector<OrderBookDelta> deltas, const bool snapshot, const std::uint64_t sequence,
                                                   const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) {
            for (const OrderBookDelta& delta: deltas) {
                switch (delta.action()) {
                    case BookAction::Add:
                    case BookAction::Update:
                        if (delta.size().precision() != size_precision) {
                            return std::nullopt;
                        }
                        [[fallthrough]];
                    case BookAction::Delete:
                        if (delta.price().precision() != price_precision) {
                            return std::nullopt;
                        }
                        break;
                    case BookAction::Clear:
                        break;
                }
            }
            return OrderBookDeltas(instrument_id, price_precision, size_precision, std::move(deltas), snapshot, sequence, ts_event, ts_init);
        }

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        FixedPrecision price_precision() const noexcept {
            return _price_precision;
        }

        [[nodiscard]]
        FixedPrecision size_precision() const noexcept {
            return _size_precision;
        }

        [[nodiscard]]
        std::span<const OrderBookDelta> deltas() const noexcept {
            return _deltas;
        }

        [[nodiscard]]
        bool is_snapshot() const noexcept {
            return _snapshot;
        }

        [[nodiscard]]
        std::uint64_t sequence() const noexcept {
            return _sequence;
        }

    private:
        OrderBookDeltas(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision size_precision, std::vector<OrderBookDelta> deltas,
                        const bool snapshot, const std::uint64_t sequence, const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
            _instrument_id(instrument_id),
            _deltas(std::move(deltas)),
            _sequence(sequence),
            _price_precision(price_precision),
            _size_precision(size_precision),
            _snapshot(snapshot) {}

        InstrumentId _instrument_id;
        std::vector<OrderBookDelta> _deltas;
        std::uint64_t _sequence;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        bool _snapshot;
    };

    template<>
    struct DataTraits<OrderBookDeltas> {
        static constexpr std::string_view name = "book_deltas"; // topic "data.book_deltas.<instrument id>"

        static std::string_view key(const OrderBookDeltas& deltas) noexcept {
            return deltas.instrument_id().value();
        }
    };
}
