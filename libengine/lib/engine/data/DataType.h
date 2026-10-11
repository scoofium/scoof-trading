#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <variant>

#include "model/DataTraits.h"
#include "tools/TypePack.h"
#include "tools/str/CString.h"

namespace scoof {
    // Runtime tag of one of the data types Ts.
    template<MarketData... Ts>
    class DataType final {
        static constexpr std::array<std::string_view, sizeof...(Ts)> NAMES{std::string_view(DataTraits<Ts>::name)...};

    public:
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        static constexpr DataType of() noexcept {
            return DataType(index_of<T, Ts...>());
        }

        [[nodiscard]]
        static constexpr DataType of(const std::variant<Ts...>& data) noexcept {
            return DataType(data.index());
        }

        template<typename T>
        [[nodiscard]]
        constexpr bool is() const noexcept {
            return _index == index_of<T, Ts...>();
        }

        // Index of the type in std::variant<Ts...>.
        [[nodiscard]]
        constexpr std::size_t index() const noexcept {
            return _index;
        }

        [[nodiscard]]
        constexpr std::string_view name() const noexcept {
            return NAMES[_index];
        }

        // Bus topic the data of this type with `key` is published on: "data.<name>.<key>".
        [[nodiscard]]
        std::string topic(const std::string_view key) const {
            std::string result;
            result.reserve(PREFIX.size() + name().size() + 1 + key.size());
            result.append(PREFIX).append(name()).append(".").append(key);
            return result;
        }

        // Returns f(topic(key)), with the topic composed on the stack when it fits in
        // TOPIC_BUFFER characters: looking a topic up then allocates nothing.
        template<typename F>
        decltype(auto) with_topic(const std::string_view key, F&& f) const {
            if (PREFIX.size() + name().size() + 1 + key.size() > TOPIC_BUFFER) {
                return f(std::string_view(topic(key)));
            }

            CString<TOPIC_BUFFER> buffer;
            // Each fits, as checked above.
            static_cast<void>(buffer.append(PREFIX));
            static_cast<void>(buffer.append(name()));
            static_cast<void>(buffer.push_back('.'));
            static_cast<void>(buffer.append(key));
            return f(buffer.view());
        }

        friend constexpr bool operator==(DataType, DataType) noexcept = default;
        friend constexpr auto operator<=>(DataType, DataType) noexcept = default;

    private:
        static constexpr std::string_view PREFIX = "data.";
        static constexpr std::size_t TOPIC_BUFFER = 255;

        explicit constexpr DataType(const std::size_t index) noexcept:
            _index(index) {}

        std::size_t _index;
    };
}
