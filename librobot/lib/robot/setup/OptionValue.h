#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace scoof::robot {
    // Whether the option at args[i] has a value: an argument after it that is no option itself,
    // as in "--config --help", which would otherwise be read as a file named "--help", and help
    // never given. A value of one "-" and more is a value, as "-50" for a rebate, or "-5" that
    // its option then refuses; as libcli's ArgScanner takes them, for the other programs.
    [[nodiscard]]
    constexpr bool has_value(const std::span<const std::string_view> args, const std::size_t i) noexcept {
        return i + 1 < args.size() && !args[i + 1].starts_with("--");
    }
}
