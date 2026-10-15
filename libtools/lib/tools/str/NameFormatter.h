#pragma once

#include <format>
#include <string_view>

namespace scoof {
    // The base of the std::formatter of an enum with a to_string(), found by argument-dependent
    // lookup: the enum formats as its name. It takes a string's format spec, so that names line
    // up in columns as "{:<5}" pads them.
    template<typename E>
    struct NameFormatter: std::formatter<std::string_view> {
        // A template, as std::formattable requires, so enums format inside ranges too.
        template<typename FormatContext>
        auto format(const E value, FormatContext& context) const {
            return std::formatter<std::string_view>::format(to_string(value), context);
        }
    };
}
