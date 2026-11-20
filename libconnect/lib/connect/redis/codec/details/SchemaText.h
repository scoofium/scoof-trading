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

#include "connect/redis/codec/Absent.h"
#include "connect/redis/codec/details/Gather.h"
#include "connect/redis/codec/details/TextValues.h"
#include "model/schema/Schema.h"
#include "tools/protocol/ParseError.h"

// A schema's fields written as an entry's, and read back, whatever the type: what encode() and
// decode() of Codec.h do.
namespace scoof::redis::details {
    // Appends the name and value of `field` of `item`. An optional value that is empty is left
    // out, or written as "", as `absent` says.
    template<typename T, typename F>
    void write_field(const F& field, const T& item, const Absent absent, std::vector<std::string>& out) {
        using V = FieldValue<T, F>;
        const auto value = field.get(item);
        if constexpr (OptionalValue<V>::value) {
            if (!value && absent == Absent::omit) {
                return;
            }
            out.emplace_back(field.name);
            out.push_back(value ? text_of(*value) : std::string());
        } else {
            out.emplace_back(field.name);
            out.push_back(text_of(value));
        }
    }

    template<HasSchema T>
    void write_fields(const T& item, const Absent absent, std::vector<std::string>& out) {
        std::apply([&](const auto&... field) { (write_field(field, item, absent, out), ...); }, Schema<T>::fields);
    }

    // What make() takes for the field `F` of `T`.
    template<typename T, typename F>
    using MakeValue = ReadValue<FieldValue<T, F>>;

    // A value of the kind `V` from `text`: an enum by its field's values, anything else by its kind.
    template<typename V, typename F>
    [[nodiscard]]
    std::optional<V> parse(const F& field, const std::string_view text) {
        if constexpr (std::is_enum_v<V>) {
            return enum_of(text, field.values);
        } else {
            return value_of<V>(text);
        }
    }

    // The value of `field`, which `text` holds if the entry has it; nothing, setting `error`,
    // when the entry lacks a field it must have, or its text is not one of its values. An
    // optional field the entry lacks, or has as "", has no value. Nothing more is read once
    // `error` is set.
    template<typename T, typename F>
    [[nodiscard]]
    std::optional<MakeValue<T, F>> read_field(const F& field, const std::optional<std::string_view>& text, std::optional<protocol::ParseError>& error) {
        using V = MakeValue<T, F>;
        if (error) {
            return std::nullopt;
        }
        if constexpr (OptionalValue<V>::value) {
            if (!text || text->empty()) {
                return V{};
            }
            auto value = parse<typename V::value_type>(field, *text);
            if (!value) {
                error = protocol::ParseError{.errc = protocol::ParseErrc::invalid_field, .field = field.name};
                return std::nullopt;
            }
            return V(std::move(*value));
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
    // the first field at fault is the one named; then built by its schema's make(), given
    // `context` first, whose refusal is an invalid_field of the field it names.
    template<MadeFromFields T, std::size_t N, typename... Context>
    [[nodiscard]]
    std::expected<T, protocol::ParseError> read_fields(const Found<N>& found, const Context&... context) {
        const auto& fields = Schema<T>::fields;
        return [&]<std::size_t... I>(std::index_sequence<I...>) -> std::expected<T, protocol::ParseError> {
            std::optional<protocol::ParseError> error;
            // A braced list is evaluated in order.
            std::tuple values{read_field<T>(std::get<I>(fields), found[I], error)...};
            if (error) {
                return std::unexpected(*error);
            }
            auto item = Schema<T>::make(context..., std::move(*std::get<I>(values))...);
            if (!item) {
                return std::unexpected(protocol::ParseError{.errc = protocol::ParseErrc::invalid_field, .field = item.error().field});
            }
            return std::move(*item);
        }(std::make_index_sequence<N>{});
    }
}
