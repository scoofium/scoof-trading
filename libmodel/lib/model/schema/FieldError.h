#pragma once

#include <string_view>

namespace scoof {
    // Why a Schema's make() refused the values it was given: the field at fault, by its name in
    // the schema, whose value makes no sense alone or with the others.
    struct FieldError final {
        std::string_view field;

        friend constexpr bool operator==(const FieldError&, const FieldError&) noexcept = default;
    };
}
