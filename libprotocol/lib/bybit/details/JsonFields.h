#pragma once

// Internal to the parser's .cpp files: it brings in simdjson, which the public headers keep out.

#include <charconv>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include <simdjson.h>

#include "bybit/details/ParseEnum.h"
#include "bybit/parser/BybitParseError.h"
#include "common/DecimalText.h"

namespace scoof::bybit::details {
    namespace dom = simdjson::dom;

    // Reads the fields of one message, remembering the first one that failed. Reads after a
    // failure still return values, defaults, so that a reader can carry on to the end and
    // check failed() once instead of after every field.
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

        // The field `key` of `object`, or nothing if it is absent or null.
        [[nodiscard]]
        static std::optional<dom::element> find(const dom::object object, const std::string_view key) noexcept {
            dom::element element;
            if (object.at_key(key).get(element) != simdjson::SUCCESS || element.is_null()) {
                return std::nullopt;
            }
            return element;
        }

        // The field `key`, which must be there.
        [[nodiscard]]
        std::optional<dom::element> require(const dom::object object, const std::string_view key) noexcept {
            auto element = find(object, key);
            if (!element) {
                fail(ParseErrc::missing_field, key);
            }
            return element;
        }

        [[nodiscard]]
        dom::object object(const dom::element element, const std::string_view key) noexcept {
            dom::object result;
            if (element.get_object().get(result) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
            }
            return result;
        }

        [[nodiscard]]
        dom::array array(const dom::object object, const std::string_view key) noexcept {
            dom::array result;
            if (const auto element = require(object, key); element && element->get_array().get(result) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
            }
            return result;
        }

        // Strings

        [[nodiscard]]
        std::optional<std::string_view> optional_view(const dom::object object, const std::string_view key) noexcept {
            const auto element = find(object, key);
            if (!element) {
                return std::nullopt;
            }
            std::string_view text;
            if (element->get_string().get(text) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            return text;
        }

        [[nodiscard]]
        std::string_view view(const dom::object object, const std::string_view key) noexcept {
            if (!find(object, key)) {
                fail(ParseErrc::missing_field, key);
                return {};
            }
            return optional_view(object, key).value_or(std::string_view{});
        }

        [[nodiscard]]
        std::string string(const dom::object object, const std::string_view key) {
            return std::string(view(object, key));
        }

        // An absent field is empty.
        [[nodiscard]]
        std::string optional_string(const dom::object object, const std::string_view key) {
            return std::string(optional_view(object, key).value_or(std::string_view{}));
        }

        // Decimals, which Bybit writes as strings

        // Nothing if absent or "", as Bybit writes a value that does not apply.
        [[nodiscard]]
        std::optional<protocol::Decimal> optional_decimal(const dom::object object, const std::string_view key) noexcept {
            const auto text = optional_view(object, key);
            if (!text || text->empty()) {
                return std::nullopt;
            }
            return decimal_of(*text, key);
        }

        [[nodiscard]]
        protocol::Decimal decimal(const dom::object object, const std::string_view key) noexcept {
            if (const auto value = optional_decimal(object, key)) {
                return *value;
            }
            fail(find(object, key) ? ParseErrc::invalid_field : ParseErrc::missing_field, key);
            return protocol::Decimal(0, 0);
        }

        [[nodiscard]]
        protocol::Decimal decimal_of(const std::string_view text, const std::string_view key) noexcept {
            const auto value = protocol::parse_decimal(text);
            if (!value) {
                fail(ParseErrc::invalid_field, key);
                return protocol::Decimal(0, 0);
            }
            return *value;
        }

        // Integers, which Bybit writes as numbers or, in private topics, as strings

        [[nodiscard]]
        std::optional<std::int64_t> optional_integer(const dom::object object, const std::string_view key) noexcept {
            const auto element = find(object, key);
            if (!element) {
                return std::nullopt;
            }
            std::int64_t value = 0;
            if (element->get_int64().get(value) == simdjson::SUCCESS) {
                return value;
            }
            std::string_view text;
            if (element->get_string().get(text) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            if (text.empty()) {
                return std::nullopt; // does not apply
            }
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc{} || end != text.data() + text.size()) {
                fail(ParseErrc::invalid_field, key);
                return std::nullopt;
            }
            return value;
        }

        [[nodiscard]]
        std::int64_t integer(const dom::object object, const std::string_view key) noexcept {
            if (const auto value = optional_integer(object, key)) {
                return *value;
            }
            fail(find(object, key) ? ParseErrc::invalid_field : ParseErrc::missing_field, key);
            return 0;
        }

        // A count that is never negative; 0 if absent.
        [[nodiscard]]
        std::uint64_t optional_count(const dom::object object, const std::string_view key) noexcept {
            const auto value = optional_integer(object, key).value_or(0);
            if (value < 0) {
                fail(ParseErrc::invalid_field, key);
                return 0;
            }
            return static_cast<std::uint64_t>(value);
        }

        [[nodiscard]]
        std::chrono::milliseconds time(const dom::object object, const std::string_view key) noexcept {
            return std::chrono::milliseconds(integer(object, key));
        }

        [[nodiscard]]
        std::optional<std::chrono::milliseconds> optional_time(const dom::object object, const std::string_view key) noexcept {
            const auto value = optional_integer(object, key);
            return value ? std::optional(std::chrono::milliseconds(*value)) : std::nullopt;
        }

        // Booleans

        [[nodiscard]]
        bool optional_bool(const dom::object object, const std::string_view key, const bool otherwise) noexcept {
            const auto element = find(object, key);
            if (!element) {
                return otherwise;
            }
            bool value = false;
            if (element->get_bool().get(value) != simdjson::SUCCESS) {
                fail(ParseErrc::invalid_field, key);
                return otherwise;
            }
            return value;
        }

        [[nodiscard]]
        bool boolean(const dom::object object, const std::string_view key) noexcept {
            if (!find(object, key)) {
                fail(ParseErrc::missing_field, key);
                return false;
            }
            return optional_bool(object, key, false);
        }

        // Enumerations, by the names their enum_names() list (bybit/enums/)

        // Nothing if absent or "".
        template<typename E>
        [[nodiscard]]
        std::optional<E> optional_enum(const dom::object object, const std::string_view key) noexcept {
            const auto text = optional_view(object, key);
            if (!text || text->empty()) {
                return std::nullopt;
            }
            const auto value = parse<E>(*text);
            if (!value) {
                fail(ParseErrc::invalid_field, key);
            }
            return value;
        }

        template<typename E>
        [[nodiscard]]
        E enumeration(const dom::object object, const std::string_view key) noexcept {
            if (const auto value = optional_enum<E>(object, key)) {
                return *value;
            }
            fail(find(object, key) ? ParseErrc::invalid_field : ParseErrc::missing_field, key);
            return E{};
        }

    private:
        std::optional<ParseError> _error;
    };
}
