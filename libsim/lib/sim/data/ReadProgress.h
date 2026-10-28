#pragma once

#include <cstdint>
#include <optional>

namespace scoof::sim {
    // How far a reader of a file got, as a TrackedReader writes it down: the items it gave, the
    // rows it left out, of those it can, and why it stopped before the end, if it did.
    template<typename Error>
    struct ReadProgress final {
        std::uint64_t items = 0;
        std::uint64_t skipped = 0;
        std::optional<Error> error{};
    };
}
