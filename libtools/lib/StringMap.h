#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace scoof {
    /// Lets string-keyed maps be probed with a string_view, without building a std::string.
    struct StringHash {
        using is_transparent = void;

        [[nodiscard]]
        std::size_t operator()(const std::string_view s) const noexcept {
            return std::hash<std::string_view>{}(s);
        }
    };

    template<typename V>
    using StringMap = std::unordered_map<std::string, V, StringHash, std::equal_to<>>;
}
