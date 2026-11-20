#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace scoof::redis {
    // Names and values one after the other, as the encoders append them, viewed as an entry's
    // fields; a trailing name without a value is not one. It views `parts`, which must outlive it.
    class FieldList final {
    public:
        explicit FieldList(const std::span<const std::string> parts) noexcept:
            _parts(parts) {}

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _parts.size() / 2;
        }

        [[nodiscard]]
        std::string_view name(const std::size_t index) const noexcept {
            return _parts[2 * index];
        }

        [[nodiscard]]
        std::string_view value(const std::size_t index) const noexcept {
            return _parts[2 * index + 1];
        }

    private:
        std::span<const std::string> _parts;
    };
}
