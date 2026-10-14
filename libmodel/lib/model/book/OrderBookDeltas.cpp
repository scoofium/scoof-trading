#include "model/book/OrderBookDeltas.h"

namespace scoof {
    std::optional<OrderBookDeltas> OrderBookDeltas::from(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision size_precision,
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
}
