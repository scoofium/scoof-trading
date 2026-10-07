#pragma once

// Internal to the parser's .cpp files: it brings in simdjson, which the public headers keep out.

#include <charconv>
#include <chrono>
#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include <simdjson.h>

#include "common/DecimalText.h"
#include "common/NamedEnum.h"
#include "common/ParseError.h"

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

    // Reads the fields of one message, remembering the first one that failed. Reads after a
    // failure still return values, defaults, so that a reader can carry on to the end and
    // check failed() once instead of after every field.
    //
    // Each read looks its field up once. The required kinds report an absent field as
    // missing_field; every kind reports a field of the wrong type as invalid_field.
    class Fields final {
    public:
        [[nodiscard]]
        bool failed() const noexcept {
            return _error.has_value();
        }

        [[nodiscard]]
        const ParseError& error() const noexcept {
            return *_error;
        }

        void fail(const ParseErrc errc, const std::string_view field) noexcept {
            if (!_error) {
                _error = ParseError{errc, field};
            }
        }

        // The field `key`, which must be there.
        [[nodiscard]]
        std::optional<dom::element> require(Object& object, const std::string_view key) noexcept {
            return lookup(object, key, true);
        }

        [[nodiscard]]
        dom::object object(const dom::element element, const std::string_view key) noexcept {
            dom::object result;
            if (element.get_object().get(result) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
            }
            return result;
        }

        // The object `key`, which must be there.
        [[nodiscard]]
        std::optional<dom::object> require_object(Object& object, const std::string_view key) noexcept {
            const auto element = require(object, key);
            return element ? as_object(*element, key) : std::nullopt;
        }

        [[nodiscard]]
        std::optional<dom::object> optional_object(Object& object, const std::string_view key) noexcept {
            const auto element = object.find(key);
            return element ? as_object(*element, key) : std::nullopt;
        }

        [[nodiscard]]
        dom::array array(const dom::element element, const std::string_view key) noexcept {
            dom::array result;
            if (element.get_array().get(result) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
            }
            return result;
        }

        [[nodiscard]]
        dom::array array(Object& object, const std::string_view key) noexcept {
            const auto element = require(object, key);
            return element ? array(*element, key) : dom::array{};
        }

        // Each element of `items`, which must be an object, read into a new element of `out`
        // by read(fields, item, element). Stops at the first failure; `key` names the array.
        template<typename T, typename Read>
        void objects(const dom::array items, const std::string_view key, std::vector<T>& out, Read&& read) {
            out.reserve(out.size() + items.size());
            for (const dom::element element: items) {
                dom::object raw_item;
                if (element.get_object().get(raw_item) != simdjson::SUCCESS) {
                    return fail(ParseErrc::invalid_field, key);
                }
                Object item(raw_item);
                read(*this, item, out.emplace_back());
                if (failed()) {
                    return;
                }
            }
        }

        // The same for the array `key` of `object`, which must be there.
        template<typename T, typename Read>
        void objects(Object& object, const std::string_view key, std::vector<T>& out, Read&& read) {
            const dom::array items = array(object, key);
            if (!failed()) {
                objects(items, key, out, std::forward<Read>(read));
            }
        }

        // Strings

        [[nodiscard]]
        std::optional<std::string_view> optional_view(Object& object, const std::string_view key) noexcept {
            return text(object, key, false);
        }

        [[nodiscard]]
        std::string_view view(Object& object, const std::string_view key) noexcept {
            return text(object, key, true).value_or(std::string_view{});
        }

        [[nodiscard]]
        std::string string(Object& object, const std::string_view key) {
            return std::string(view(object, key));
        }

        // An absent field is empty.
        [[nodiscard]]
        std::string optional_string(Object& object, const std::string_view key) {
            return std::string(optional_view(object, key).value_or(std::string_view{}));
        }

        // Decimals, which exchanges write as strings

        // Nothing if absent or "", as exchanges write a value that does not apply.
        [[nodiscard]]
        std::optional<Decimal> optional_decimal(Object& object, const std::string_view key) noexcept {
            const auto value = text(object, key, false);
            if (!value || value->empty()) {
                return std::nullopt;
            }
            return decimal_of(*value, key);
        }

        // As optional_decimal(), but rounded to fit when it has more digits than a Decimal holds;
        // see parse_decimal_rounded(). For valuations only, never prices or sizes.
        [[nodiscard]]
        std::optional<Decimal> optional_rounded_decimal(Object& object, const std::string_view key) noexcept {
            const auto value = text(object, key, false);
            if (!value || value->empty()) {
                return std::nullopt;
            }
            const auto parsed = parse_decimal_rounded(*value);
            if (!parsed) {
                fail(ParseErrc::invalid_field, key);
            }
            return parsed;
        }

        // "" is invalid here.
        [[nodiscard]]
        Decimal decimal(Object& object, const std::string_view key) noexcept {
            const auto value = text(object, key, true);
            return value ? decimal_of(*value, key) : Decimal(0, 0);
        }

        // As decimal_of(), rounded to fit; see parse_decimal_rounded().
        [[nodiscard]]
        Decimal rounded_decimal_of(const std::string_view text, const std::string_view key) noexcept {
            const auto value = parse_decimal_rounded(text);
            if (!value) {
                fail(ParseErrc::invalid_field, key);
                return Decimal(0, 0);
            }
            return *value;
        }

        [[nodiscard]]
        Decimal decimal_of(const std::string_view text, const std::string_view key) noexcept {
            const auto value = parse_decimal(text);
            if (!value) {
                fail(ParseErrc::invalid_field, key);
                return Decimal(0, 0);
            }
            return *value;
        }

        // Integers, written as numbers or as strings

        // Nothing if absent or ""; out of I's range is invalid.
        template<std::integral I>
        [[nodiscard]]
        std::optional<I> optional_number(Object& object, const std::string_view key) noexcept {
            return number_of<I>(object, key, false);
        }

        // "" is invalid here, as is anything out of I's range.
        template<std::integral I>
        [[nodiscard]]
        I number(Object& object, const std::string_view key) noexcept {
            return number_of<I>(object, key, true).value_or(I{});
        }

        // Nothing if absent or "".
        [[nodiscard]]
        std::optional<std::int64_t> optional_integer(Object& object, const std::string_view key) noexcept {
            return number_of<std::int64_t>(object, key, false);
        }

        // "" is invalid here.
        [[nodiscard]]
        std::int64_t integer(Object& object, const std::string_view key) noexcept {
            return number_of<std::int64_t>(object, key, true).value_or(0);
        }

        // A count, such as a sequence number, which is never negative; 0 if absent or "".
        [[nodiscard]]
        std::uint64_t optional_count(Object& object, const std::string_view key) noexcept {
            return number_of<std::uint64_t>(object, key, false).value_or(0);
        }

        [[nodiscard]]
        std::chrono::milliseconds time(Object& object, const std::string_view key) noexcept {
            return std::chrono::milliseconds(integer(object, key));
        }

        [[nodiscard]]
        std::optional<std::chrono::milliseconds> optional_time(Object& object, const std::string_view key) noexcept {
            const auto value = optional_integer(object, key);
            return value ? std::optional(std::chrono::milliseconds(*value)) : std::nullopt;
        }

        // Booleans

        [[nodiscard]]
        bool optional_bool(Object& object, const std::string_view key, const bool otherwise) noexcept {
            return flag(object, key, false).value_or(otherwise);
        }

        [[nodiscard]]
        bool boolean(Object& object, const std::string_view key) noexcept {
            return flag(object, key, true).value_or(false);
        }

        // Enumerations, by the names their enum_names() list

        // Nothing if absent or "".
        template<NamedEnum E>
        [[nodiscard]]
        std::optional<E> optional_enum(Object& object, const std::string_view key) noexcept {
            const auto value = text(object, key, false);
            if (!value || value->empty()) {
                return std::nullopt;
            }
            return enum_of<E>(*value, key);
        }

        // "" is invalid here.
        template<NamedEnum E>
        [[nodiscard]]
        E enumeration(Object& object, const std::string_view key) noexcept {
            const auto value = text(object, key, true);
            return value ? enum_of<E>(*value, key).value_or(E{}) : E{};
        }

    private:
        std::optional<dom::element> lookup(Object& object, const std::string_view key, const bool required) noexcept {
            auto element = object.find(key);
            if (!element && required) {
                fail(ParseErrc::missing_field, key);
            }
            return element;
        }

        std::optional<std::string_view> text(Object& object, const std::string_view key, const bool required) noexcept {
            const auto element = lookup(object, key, required);
            if (!element) {
                return std::nullopt;
            }
            std::string_view value;
            if (element->get_string().get(value) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            return value;
        }

        // A number, or a string of digits; "" counts as absent unless required.
        template<std::integral I>
        std::optional<I> number_of(Object& object, const std::string_view key, const bool required) noexcept {
            const auto element = lookup(object, key, required);
            if (!element) {
                return std::nullopt;
            }
            // simdjson reads 64 bits, signed or not; narrower types are checked against their range.
            using Wide = std::conditional_t<std::is_signed_v<I>, std::int64_t, std::uint64_t>;
            Wide wide = 0;
            if (element->get<Wide>().get(wide) == simdjson::SUCCESS) {
                if (!std::in_range<I>(wide)) {
                    fail(ParseErrc::invalid_field, key);
                    return std::nullopt;
                }
                return static_cast<I>(wide);
            }
            I value = 0;
            std::string_view digits;
            if (element->get_string().get(digits) != simdjson::SUCCESS || (digits.empty() && required)) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            if (digits.empty()) {
                return std::nullopt; // does not apply
            }
            const char* const end = digits.data() + digits.size();
            const auto [ptr, ec] = std::from_chars(digits.data(), end, value);
            if (ec != std::errc{} || ptr != end) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            return value;
        }

        std::optional<bool> flag(Object& object, const std::string_view key, const bool required) noexcept {
            const auto element = lookup(object, key, required);
            if (!element) {
                return std::nullopt;
            }
            bool value = false;
            if (element->get_bool().get(value) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            return value;
        }

        std::optional<dom::object> as_object(const dom::element element, const std::string_view key) noexcept {
            dom::object result;
            if (element.get_object().get(result) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            return result;
        }

        template<NamedEnum E>
        std::optional<E> enum_of(const std::string_view text, const std::string_view key) noexcept {
            const auto value = parse<E>(text);
            if (!value) {
                fail(ParseErrc::invalid_field, key);
            }
            return value;
        }

        std::optional<ParseError> _error;
    };
}
