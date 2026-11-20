#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

#include "connect/redis/codec/EntryFields.h"

namespace scoof::redis::details {
    // The value of each of `names` in an entry, in their order; nothing for a name it lacks.
    template<std::size_t N>
    using Found = std::array<std::optional<std::string_view>, N>;

    // Finds `names` among `fields` in one pass. The first field of a name counts, as for
    // RedisStreamEntry::find(); fields of other names are passed over, so that a writer may add
    // fields that older readers do not know.
    template<std::size_t N, EntryFields F>
    [[nodiscard]]
    Found<N> gather(const F& fields, const std::array<std::string_view, N>& names) {
        Found<N> found{};
        const std::size_t size = fields.size();
        for (std::size_t i = 0; i < size; ++i) {
            const std::string_view name = fields.name(i);
            for (std::size_t k = 0; k < N; ++k) {
                if (names[k] == name) {
                    if (!found[k]) {
                        found[k] = std::string_view(fields.value(i));
                    }
                    break;
                }
            }
        }
        return found;
    }
}
