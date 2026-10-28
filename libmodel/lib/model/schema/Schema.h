#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "model/schema/EnumField.h"
#include "model/schema/Field.h"
#include "model/schema/FieldError.h"

namespace scoof {
    // What a type is made of, the same in every format it is written in, so that a Redis entry
    // and a Parquet file of trades have the same fields under the same names. Nothing here
    // writes or reads anything: each format walks the fields and does so in its own way.
    //
    // A specialization, kept with its type, has:
    //
    // - `name`, the type's, e.g. "trade".
    // - `fields`, a std::tuple of Field and EnumField, in the order they are written.
    // - perhaps `make()`, which builds an item from the fields' values, given in that order,
    //   through the type's own checks: an std::expected of it, or the FieldError at fault. What
    //   an item needs besides its fields comes first, from the reader's caller: a bar, the
    //   BarType it refers to. A type that cannot be built from what it shows has none, and is
    //   only written.
    //
    // A field's value is a value of the model (a Price<>, an InstrumentId, a BarType, ...), a
    // time, a flag, a whole number, text (std::string_view), an std::optional of one, or a list
    // (an std::span of the items its type holds), which make() takes as an std::vector: see
    // ReadValue. Each format takes the kinds it can hold, and refuses the others as it compiles.
    template<typename T>
    struct Schema;

    // A type with a Schema: one that can be written.
    template<typename T>
    concept HasSchema = requires {
        { Schema<T>::name } -> std::convertible_to<std::string_view>;
        std::tuple_size<std::remove_cvref_t<decltype(Schema<T>::fields)>>::value;
    };

    // A type with a Schema that can build it: one that can be read back too.
    template<typename T>
    concept MadeFromFields = HasSchema<T> && requires { &Schema<T>::make; };

    // The names of `T`'s fields, in their order.
    template<HasSchema T>
    [[nodiscard]]
    consteval auto field_names() {
        return std::apply([](const auto&... field) { return std::array<std::string_view, sizeof...(field)>{field.name...}; }, Schema<T>::fields);
    }

    // `name`, which must be one of `T`'s fields: what names a field outside its schema, as a
    // reader's default column does, checked when it compiles, so that renaming a field cannot
    // leave a name behind. A name that is not one fails to compile: the throw is no constant.
    template<HasSchema T>
    [[nodiscard]]
    consteval std::string_view field_name(const std::string_view name) {
        for (const std::string_view field: field_names<T>()) {
            if (field == name) {
                return field;
            }
        }
        throw "not a field of the schema";
    }

    // What make() takes for a field whose value is `V`: the same, but for a list, which an item
    // shows as a view of what it holds, and is built of what is read into a vector.
    template<typename V>
    struct ReadValueOf {
        using type = V;
    };

    template<typename E>
    struct ReadValueOf<std::span<const E>> {
        using type = std::vector<E>;
    };

    template<typename V>
    using ReadValue = typename ReadValueOf<V>::type;

    // The value a field `F` reads from a `T`.
    template<typename T, typename F>
    using FieldValue = std::remove_cvref_t<decltype(std::declval<const F&>().get(std::declval<const T&>()))>;

    // Whether a field's value is an std::optional: a field that may have none, which a format
    // leaves out, or writes as null.
    template<typename V>
    struct OptionalValue: std::false_type {};

    template<typename V>
    struct OptionalValue<std::optional<V>>: std::true_type {};
}
