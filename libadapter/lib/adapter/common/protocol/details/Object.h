#pragma once

// Internal to the parser's .cpp files: it brings in simdjson, which the public headers keep out.

#include <optional>
#include <string_view>

#include <simdjson.h>

namespace scoof::protocol::details {
    namespace dom = simdjson::dom;

    // A JSON object whose fields are looked up from where the last lookup stopped, wrapping
    // around. simdjson's at_key() scans from the first field every time, which makes reading
    // all n fields of an object O(n^2); exchanges write the fields of a message in a fixed order,
    // and a reader that asks for them in that order finds each one at the cursor. Asking out
    // of order is still correct, only slower.
    class Object final {
    public:
        explicit Object(const dom::object object) noexcept:
            _object(object),
            _cursor(object.begin()) {}

        // The field `key`, or nothing if it is absent or null.
        [[nodiscard]]
        std::optional<dom::element> find(const std::string_view key) noexcept {
            const auto end = _object.end();
            for (auto it = _cursor; it != end; ++it) {
                if (it.key_equals(key)) {
                    return found(it);
                }
            }
            for (auto it = _object.begin(); it != _cursor; ++it) {
                if (it.key_equals(key)) {
                    return found(it);
                }
            }
            return std::nullopt;
        }

        [[nodiscard]]
        bool contains(const std::string_view key) noexcept {
            return find(key).has_value();
        }

    private:
        [[nodiscard]]
        std::optional<dom::element> found(dom::object::iterator it) noexcept {
            const dom::element value = it.value();
            _cursor = ++it;
            if (value.is_null()) {
                return std::nullopt;
            }
            return value;
        }

        dom::object _object;
        dom::object::iterator _cursor;
    };
}
