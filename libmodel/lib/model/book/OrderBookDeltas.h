#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "model/DataTraits.h"
#include "model/Message.h"
#include "model/book/BookAction.h"
#include "model/book/OrderBookDelta.h"
#include "model/domain/InstrumentId.h"
#include "model/schema/Field.h"
#include "model/schema/FieldError.h"
#include "model/schema/Schema.h"
#include "tools/decimal/DynamicPrecision.h"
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
                                                   const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local);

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
                        const bool snapshot, const std::uint64_t sequence, const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) noexcept:
            Message(ts_venue, ts_local),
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

    // The precisions are fields of their own, as a book may have no level to show them.
    template<>
    struct Schema<OrderBookDeltas> {
        static constexpr std::string_view name = "book";

        static constexpr std::tuple fields{
            Field{"instrument", [](const OrderBookDeltas& book) { return book.instrument_id(); }},
            Field{"snapshot", [](const OrderBookDeltas& book) { return book.is_snapshot(); }},
            Field{"sequence", [](const OrderBookDeltas& book) { return book.sequence(); }},
            Field{"price_precision", [](const OrderBookDeltas& book) { return book.price_precision(); }},
            Field{"size_precision", [](const OrderBookDeltas& book) { return book.size_precision(); }},
            Field{"deltas", [](const OrderBookDeltas& book) { return book.deltas(); }},
            Field{"ts_venue", [](const OrderBookDeltas& book) { return book.ts_venue(); }},
            Field{"ts_local", [](const OrderBookDeltas& book) { return book.ts_local(); }},
        };

        [[nodiscard]]
        static std::expected<OrderBookDeltas, FieldError> make(const InstrumentId& instrument_id, const bool snapshot, const std::uint64_t sequence,
                                                               const FixedPrecision price_precision, const FixedPrecision size_precision, std::vector<OrderBookDelta> deltas,
                                                               const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) {
            // DYNAMIC_PRECISION marks a precision known at run time, and is none itself.
            if (price_precision >= DYNAMIC_PRECISION) {
                return std::unexpected(FieldError{"price_precision"});
            }
            if (size_precision >= DYNAMIC_PRECISION) {
                return std::unexpected(FieldError{"size_precision"});
            }
            auto book = OrderBookDeltas::from(instrument_id, price_precision, size_precision, std::move(deltas), snapshot, sequence, ts_venue, ts_local);
            if (!book) {
                return std::unexpected(FieldError{"deltas"}); // a level not at the book's precisions
            }
            return std::move(*book);
        }
    };

    template<>
    struct DataTraits<OrderBookDeltas> {
        static constexpr std::string_view name = "book_deltas"; // topic "data.book_deltas.<instrument id>"

        static std::string_view key(const OrderBookDeltas& deltas) noexcept {
            return deltas.instrument_id().value();
        }
    };
}
