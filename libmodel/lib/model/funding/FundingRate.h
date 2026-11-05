#pragma once

#include <chrono>
#include <expected>
#include <optional>
#include <string_view>
#include <tuple>

#include "model/DataTraits.h"
#include "model/Message.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Rate.h"
#include "model/schema/Field.h"
#include "model/schema/FieldError.h"
#include "model/schema/Schema.h"

namespace scoof {
    // The funding rate of a perpetual: what holders of it pay each other at `funding_time`, as a
    // share of their position's value at the mark price. Above zero, longs pay shorts; below,
    // shorts pay longs.
    //
    // One that comes before its funding time is the venue's forecast, which may change until
    // then; one that comes at or after it is the rate charged. The mark price is the venue's,
    // when it gave one.
    class FundingRate final: public Message {
    public:
        FundingRate(const InstrumentId& instrument_id, const Rate<> rate, const std::chrono::milliseconds funding_time, const std::optional<Price<>> mark_price,
                    const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) noexcept:
            Message(ts_venue, ts_local),
            _instrument_id(instrument_id),
            _rate(rate),
            _mark_price(mark_price),
            _funding_time(funding_time) {}

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        Rate<> rate() const noexcept {
            return _rate;
        }

        // When the rate is charged, in milliseconds since the Unix epoch.
        [[nodiscard]]
        std::chrono::milliseconds funding_time() const noexcept {
            return _funding_time;
        }

        [[nodiscard]]
        const std::optional<Price<>>& mark_price() const noexcept {
            return _mark_price;
        }

        // Whether this is the rate charged rather than a forecast of it.
        [[nodiscard]]
        bool is_settled() const noexcept {
            return ts_venue() >= _funding_time;
        }

    private:
        InstrumentId _instrument_id;
        Rate<> _rate;
        std::optional<Price<>> _mark_price;
        std::chrono::milliseconds _funding_time;
    };

    template<>
    struct Schema<FundingRate> {
        static constexpr std::string_view name = "funding";

        static constexpr std::tuple fields{
            Field{"instrument", [](const FundingRate& funding) { return funding.instrument_id(); }},
            Field{"rate", [](const FundingRate& funding) { return funding.rate(); }},
            Field{"funding_time", [](const FundingRate& funding) { return funding.funding_time(); }},
            Field{"mark_price", [](const FundingRate& funding) { return funding.mark_price(); }},
            Field{"ts_venue", [](const FundingRate& funding) { return funding.ts_venue(); }},
            Field{"ts_local", [](const FundingRate& funding) { return funding.ts_local(); }},
        };

        [[nodiscard]]
        static std::expected<FundingRate, FieldError> make(const InstrumentId& instrument_id, const Rate<> rate, const std::chrono::milliseconds funding_time,
                                                           const std::optional<Price<>> mark_price, const std::chrono::milliseconds ts_venue,
                                                           const std::chrono::milliseconds ts_local) noexcept {
            return FundingRate(instrument_id, rate, funding_time, mark_price, ts_venue, ts_local);
        }
    };

    template<>
    struct DataTraits<FundingRate> {
        static constexpr std::string_view name = "funding_rates"; // topic "data.funding_rates.<instrument id>"

        static std::string_view key(const FundingRate& funding) noexcept {
            return funding.instrument_id().value();
        }
    };
}
