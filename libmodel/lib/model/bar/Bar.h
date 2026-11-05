#pragma once

#include <algorithm>
#include <chrono>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

#include "model/DataTraits.h"
#include "model/Message.h"
#include "model/bar/BarType.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/schema/Field.h"
#include "model/schema/FieldError.h"
#include "model/schema/Schema.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // The open, high, low and close prices of a span of updates, and the volume traded in it.
    //
    // It refers to its BarType, which must outlive it, rather than holding a copy of it: an
    // InstrumentId and a specification would double its size. A pointer rather than a
    // reference, so that bars, and the engine's variants of them, can be assigned and sorted.
    //
    // ts_venue is when the bar closed, and always that; when it opened is not kept. Of a bar of
    // time it is the end of its span, worked out rather than stamped: the first moment no longer
    // in it, and the next bar's start, so that it opened `interval` before. Of a bar of ticks,
    // volume or value it is the time of the update that completed it.
    //
    // ts_local is when it was made here, which comes to different things: when a venue's bar
    // arrived, when a venue's history was fetched, however long after, and of a bar made here, when
    // the update that closed it arrived, or the timer went off, which in a quiet market is well
    // after its span ended. So only of a bar a venue pushed is the difference of the two a delay.
    class Bar final: public Message {
    public:
        // Nothing unless the four prices share a precision, and the high and low bound the
        // others, as they would for prices from a real span.
        [[nodiscard]]
        static std::optional<Bar> from(const BarType& bar_type, const Price<> open, const Price<> high, const Price<> low, const Price<> close, const Quantity<> volume, const VenueTime ts_venue, const LocalTime ts_local) noexcept {
            const auto precision = open.precision();
            if (high.precision() != precision || low.precision() != precision || close.precision() != precision) {
                return std::nullopt;
            }
            if (high < std::max({open, low, close}) || low > std::min({open, high, close})) {
                return std::nullopt;
            }
            return Bar(bar_type, open, high, low, close, volume, ts_venue, ts_local);
        }

        [[nodiscard]]
        const BarType& bar_type() const noexcept {
            return *_bar_type;
        }

        [[nodiscard]]
        Price<> open() const noexcept {
            return Price<>(_open, _price_precision);
        }

        [[nodiscard]]
        Price<> high() const noexcept {
            return Price<>(_high, _price_precision);
        }

        [[nodiscard]]
        Price<> low() const noexcept {
            return Price<>(_low, _price_precision);
        }

        [[nodiscard]]
        Price<> close() const noexcept {
            return Price<>(_close, _price_precision);
        }

        [[nodiscard]]
        Quantity<> volume() const noexcept {
            return Quantity<>(_volume, _volume_precision);
        }

    private:
        Bar(const BarType& bar_type, const Price<> open, const Price<> high, const Price<> low, const Price<> close, const Quantity<> volume, const VenueTime ts_venue, const LocalTime ts_local) noexcept:
            Message(ts_venue, ts_local),
            _bar_type(&bar_type),
            _open(open.raw()),
            _high(high.raw()),
            _low(low.raw()),
            _close(close.raw()),
            _volume(volume.raw()),
            _price_precision(open.precision()),
            _volume_precision(volume.precision()) {}

        const BarType* _bar_type; // not owned: must outlive the bar, never null
        SignedFixedValue _open;
        SignedFixedValue _high;
        SignedFixedValue _low;
        SignedFixedValue _close;
        FixedValue _volume;
        FixedPrecision _price_precision;
        FixedPrecision _volume_precision;
    };

    template<>
    struct Schema<Bar> {
        static constexpr std::string_view name = "bar";

        static constexpr std::tuple fields{
            Field{"bar_type", [](const Bar& bar) { return bar.bar_type(); }},
            Field{"open", [](const Bar& bar) { return bar.open(); }},
            Field{"high", [](const Bar& bar) { return bar.high(); }},
            Field{"low", [](const Bar& bar) { return bar.low(); }},
            Field{"close", [](const Bar& bar) { return bar.close(); }},
            Field{"volume", [](const Bar& bar) { return bar.volume(); }},
            Field{"ts_venue", [](const Bar& bar) { return bar.ts_venue(); }},
            Field{"ts_local", [](const Bar& bar) { return bar.ts_local(); }},
        };

        // A bar refers to its BarType rather than holding one, so the reader's caller gives the
        // type its bars are of, `of`, which must outlive them: a bar written of another is refused.
        [[nodiscard]]
        static std::expected<Bar, FieldError> make(const BarType& of, const BarType& bar_type, const Price<> open, const Price<> high, const Price<> low, const Price<> close,
                                                   const Quantity<> volume, const VenueTime ts_venue, const LocalTime ts_local) noexcept {
            if (bar_type != of) {
                return std::unexpected(FieldError{"bar_type"});
            }
            // Bar::from() refuses prices of different precisions too; this names the one at fault.
            if (high.precision() != open.precision()) {
                return std::unexpected(FieldError{"high"});
            }
            if (low.precision() != open.precision()) {
                return std::unexpected(FieldError{"low"});
            }
            if (close.precision() != open.precision()) {
                return std::unexpected(FieldError{"close"});
            }
            const auto bar = Bar::from(of, open, high, low, close, volume, ts_venue, ts_local);
            if (!bar) {
                return std::unexpected(FieldError{"high"}); // the high and low do not bound the others
            }
            return *bar;
        }
    };

    template<>
    struct DataTraits<Bar> {
        static constexpr std::string_view name = "bars"; // topic "data.bars.<bar type>"

        // Built on the fly, but bars are rare next to the quotes and trades they are made from.
        static std::string key(const Bar& bar) {
            return bar.bar_type().to_string();
        }
    };
}
