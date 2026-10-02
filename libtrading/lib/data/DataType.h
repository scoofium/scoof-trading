#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <variant>

#include "DataTraits.h"
#include "tools/TypePack.h"

namespace scoof {
    /// Runtime tag of one of the data types Ts.
    template<MarketData... Ts>
    class DataType final {
        static constexpr std::array<std::string_view, sizeof...(Ts)> NAMES{std::string_view(DataTraits<Ts>::name)...};

    public:
        template<typename T> requires detail::one_of<T, Ts...>
        [[nodiscard]]
        static constexpr DataType of() noexcept {
            return DataType(detail::index_of<T, Ts...>());
        }

        [[nodiscard]]
        static constexpr DataType of(const std::variant<Ts...>& data) noexcept {
            return DataType(data.index());
        }

        template<typename T>
        [[nodiscard]]
        constexpr bool is() const noexcept {
            return _index == detail::index_of<T, Ts...>();
        }

        /// Index of the type in std::variant<Ts...>.
        [[nodiscard]]
        constexpr std::size_t index() const noexcept {
            return _index;
        }

        [[nodiscard]]
        constexpr std::string_view name() const noexcept {
            return NAMES[_index];
        }

        /// Bus topic the data of this type with `key` is published on: "data.<name>.<key>".
        [[nodiscard]]
        std::string topic(const std::string_view key) const {
            constexpr std::string_view prefix = "data.";
            std::string result;
            result.reserve(prefix.size() + name().size() + 1 + key.size());
            result.append(prefix).append(name()).append(".").append(key);
            return result;
        }

        friend constexpr bool operator==(DataType, DataType) noexcept = default;
        friend constexpr auto operator<=>(DataType, DataType) noexcept = default;

    private:
        explicit constexpr DataType(const std::size_t index) noexcept:
            _index(index) {}

        std::size_t _index;
    };
}
