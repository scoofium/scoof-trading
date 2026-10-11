#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace scoof::adapter::details {
    // Hashes strings by their text, so that a map keyed by std::string is searched by a view
    // without building a string.
    struct StringHash final {
        using is_transparent = void;

        std::size_t operator()(const std::string_view text) const noexcept {
            return std::hash<std::string_view>{}(text);
        }
    };

    template<typename T>
    using StringMap = std::unordered_map<std::string, T, StringHash, std::equal_to<>>;
}
