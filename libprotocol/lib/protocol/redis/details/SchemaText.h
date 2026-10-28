#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "model/schema/Schema.h"
#include "protocol/common/ParseError.h"
#include "protocol/redis/details/Fields.h"
#include "protocol/redis/details/TextValues.h"

// A schema's fields written as an entry's, and read back, whatever the type: what the generic
// encode() and decode() of Encoders.h and Decoders.h do.
namespace scoof::redis::details {
    // A field's value read from text: an enum by its field's values, anything else by its type.
    template<typename V, typename F>
    [[nodiscard]]
    std::optional<V> parse(const F& field, const std::string_view text) noexcept {
        if constexpr (std::is_enum_v<V>) {
            return enum_of(text, field.values);
        } else {
            return value_of<V>(text);
        }
    }

    // Appends the name and value of `field` of `item`; nothing for an optional value that is
    // empty, so that an entry has only the fields that have values.
    template<typename T, typename F>
    void write_field(const F& field, const T& item, std::vector<std::string>& out) {
        using V = FieldValue<T, F>;
        const auto value = field.get(item);
        if constexpr (OptionalValue<V>::value) {
            if (!value) {
                return;
            }
            out.emplace_back(field.name);
            out.push_back(text_of(*value));
        } else {
            out.emplace_back(field.name);
            out.push_back(text_of(value));
        }
    }

    template<HasSchema T>
    void write_fields(const T& item, std::vector<std::string>& out) {
        std::apply([&](const auto&... field) { (write_field(field, item, out), ...); }, Schema<T>::fields);
    }

    // The value of `field`, which `text` holds if the entry has it; nothing, setting `error`,
    // when the entry lacks a field it must have, or its text is not one of its values. An
    // optional field the entry lacks is read as empty. Nothing more is read once `error` is set.
    template<typename T, typename F>
    [[nodiscard]]
    std::optional<FieldValue<T, F>> read_field(const F& field, const std::optional<std::string_view>& text, std::optional<protocol::ParseError>& error) {
        using V = FieldValue<T, F>;
        if (error) {
            return std::nullopt;
        }
        if constexpr (OptionalValue<V>::value) {
            if (!text) {
                return V{};
            }
            const auto value = parse<typename V::value_type>(field, *text);
            if (!value) {
                error = protocol::ParseError{.errc = protocol::ParseErrc::invalid_field, .field = field.name};
                return std::nullopt;
            }
            return V(*value);
        } else {
            if (!text) {
                error = protocol::ParseError{.errc = protocol::ParseErrc::missing_field, .field = field.name};
                return std::nullopt;
            }
            auto value = parse<V>(field, *text);
            if (!value) {
                error = protocol::ParseError{.errc = protocol::ParseErrc::invalid_field, .field = field.name};
            }
            return value;
        }
    }

    // A `T` of the values `found` for its fields, in their order, read in that order, so that
    // the first field at fault is the one named; then built by its schema's make(), whose
    // refusal is an invalid_field of the field it names.
    template<MadeFromFields T, std::size_t N>
    [[nodiscard]]
    std::expected<T, protocol::ParseError> read_fields(const Found<N>& found) {
        const auto& fields = Schema<T>::fields;
        return [&]<std::size_t... I>(std::index_sequence<I...>) -> std::expected<T, protocol::ParseError> {
            std::optional<protocol::ParseError> error;
            // A braced list is evaluated in order.
            const std::tuple values{read_field<T>(std::get<I>(fields), found[I], error)...};
            if (error) {
                return std::unexpected(*error);
            }
            auto item = Schema<T>::make(*std::get<I>(values)...);
            if (!item) {
                return std::unexpected(protocol::ParseError{.errc = protocol::ParseErrc::invalid_field, .field = item.error().field});
            }
            return std::move(*item);
        }(std::make_index_sequence<N>{});
    }
}
