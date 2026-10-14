#include "model/instrument/Instruments.h"

namespace scoof {
    const Instrument& Instruments::add(Instrument instrument) {
        const std::string_view id = spec_of(instrument).id().value();
        if (const auto it = _by_id.find(id); it != _by_id.end()) {
            it->second = std::move(instrument);
            return it->second;
        }
        // The id fits, as an InstrumentId's value does.
        return _by_id.emplace(Key::from_unchecked(id), std::move(instrument)).first->second;
    }
}
