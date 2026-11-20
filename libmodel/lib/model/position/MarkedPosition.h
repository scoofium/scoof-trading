#pragma once

#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>

#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Timestamp.h"
#include "model/position/Commission.h"
#include "model/position/Position.h"
#include "model/position/PositionSide.h"
#include "model/schema/EnumField.h"
#include "model/schema/Field.h"
#include "model/schema/Schema.h"

namespace scoof {
    // A position valued at `mark`, the price it would close at now, such as the bid for a long,
    // at `ts_local`, when it was valued here: what is shown of a position, as a dashboard does,
    // or kept of it, a row each time. A mark it cannot be valued at, of another precision than
    // its instrument's, is no mark of it. It views `position`, which must outlive it.
    class MarkedPosition final {
    public:
        MarkedPosition(const Position& position, const std::optional<Price> mark, const LocalTime ts_local) noexcept:
            _position(&position),
            _unrealized(mark ? position.unrealized_pnl(*mark) : std::nullopt),
            _mark(_unrealized ? mark : std::nullopt),
            _ts_local(ts_local) {}

        [[nodiscard]]
        const Position& position() const noexcept {
            return *_position;
        }

        // Nothing without a mark, or with one it cannot be valued at.
        [[nodiscard]]
        std::optional<Price> mark() const noexcept {
            return _mark;
        }

        // What the open quantity would make closed at the mark, before commissions; nothing
        // without a mark.
        [[nodiscard]]
        std::optional<Money> unrealized_pnl() const noexcept {
            return _unrealized;
        }

        [[nodiscard]]
        LocalTime ts_local() const noexcept {
            return _ts_local;
        }

    private:
        const Position* _position; // not owned, never null
        std::optional<Money> _unrealized;
        std::optional<Price> _mark;
        LocalTime _ts_local;
    };

    // Written only: a position is made of fills, not of what it shows.
    template<>
    struct Schema<MarkedPosition> {
        static constexpr std::string_view name = "position";

        static constexpr std::tuple fields{
            Field{"instrument", [](const MarkedPosition& marked) { return marked.position().instrument_id(); }},
            EnumField{"side", [](const MarkedPosition& marked) { return marked.position().side(); },
                      std::array{PositionSide::Flat, PositionSide::Long, PositionSide::Short}},
            Field{"quantity", [](const MarkedPosition& marked) { return marked.position().quantity(); }},
            Field{"average_price", [](const MarkedPosition& marked) { return marked.position().average_open_price(); }},
            Field{"mark", [](const MarkedPosition& marked) { return marked.mark(); }},
            Field{"realized_pnl", [](const MarkedPosition& marked) { return marked.position().realized_pnl(); }},
            Field{"unrealized_pnl", [](const MarkedPosition& marked) { return marked.unrealized_pnl(); }},
            Field{"funding", [](const MarkedPosition& marked) { return marked.position().funding(); }},
            Field{"commissions", [](const MarkedPosition& marked) { return marked.position().commissions(); }},
            Field{"fills", [](const MarkedPosition& marked) { return marked.position().fill_count(); }},
            Field{"ts_opened", [](const MarkedPosition& marked) { return marked.position().ts_opened(); }},
            Field{"ts_last_venue", [](const MarkedPosition& marked) { return marked.position().ts_last_venue(); }},
            Field{"ts_last_local", [](const MarkedPosition& marked) { return marked.position().ts_last_local(); }},
            Field{"ts_local", [](const MarkedPosition& marked) { return marked.ts_local(); }},
        };
    };
}
