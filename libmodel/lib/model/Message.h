#pragma once

#include "model/domain/Timestamp.h"

namespace scoof {
    // What every piece of market data has: when it happened at the venue, and when it was made here.
    class Message {
    public:
        explicit Message(const VenueTime ts_venue, const LocalTime ts_local) noexcept:
            _ts_venue(ts_venue),
            _ts_local(ts_local) {}

        [[nodiscard]]
        VenueTime ts_venue() const noexcept {
            return _ts_venue;
        }

        [[nodiscard]]
        LocalTime ts_local() const noexcept {
            return _ts_local;
        }

    private:
        VenueTime _ts_venue; // venue's time of the event
        LocalTime _ts_local; // local time of the event, when the message was recieved or made
    };
}
