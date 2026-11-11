#pragma once

#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string_view>

#include "cli/OptionError.h"

namespace scoof::cli {
    // The arguments of a command line, one at a time, as every program here reads them: an
    // option starts with "-", and takes its value, if it has one, from the argument after it;
    // anything else is an operand, as a file; and "--" ends the options, everything after it
    // an operand, so that a file may be named "-x". A lone "-" is an operand too.
    //
    //   ArgScanner args(arguments);
    //   while (const auto arg = args.next()) {
    //       if (args.operand()) { ... }
    //       else if (*arg == "--out") { const auto value = args.value(); ... }
    //       else { return std::unexpected(args.unknown()); }
    //   }
    class ArgScanner final {
    public:
        explicit ArgScanner(const std::span<const std::string_view> args) noexcept:
            _args(args) {}

        // The next argument; nothing once there is none. "--" is passed over, not given.
        [[nodiscard]]
        std::optional<std::string_view> next() noexcept {
            if (_next < _args.size() && !_operands_only && _args[_next] == "--") {
                _operands_only = true;
                ++_next;
            }
            if (_next == _args.size()) {
                return std::nullopt;
            }
            _current = _args[_next++];
            _operand = _operands_only || !_current.starts_with('-') || _current == "-";
            return _current;
        }

        // Whether the argument next() gave last is an operand rather than an option.
        [[nodiscard]]
        bool operand() const noexcept {
            return _operand;
        }

        // The value of the option next() gave last: the argument after it, taken so that next()
        // goes on after both. Missing if there is none, or it is an option itself, as in
        // "--out --help", which would otherwise be read as a directory named "--help". A value
        // of one "-" and more is taken, as "-1" for a number its option then refuses.
        [[nodiscard]]
        std::expected<std::string_view, OptionError> value() {
            if (_next == _args.size() || _args[_next].starts_with("--")) {
                return std::unexpected(OptionError{OptionErrc::missing_value, std::format("{} needs a value", _current)});
            }
            return _args[_next++];
        }

        // That the argument next() gave last is no option of the program's.
        [[nodiscard]]
        OptionError unknown() const {
            return OptionError{OptionErrc::unknown_option, std::format("{}: no such option", _current)};
        }

    private:
        std::span<const std::string_view> _args;
        std::size_t _next = 0;
        std::string_view _current{};
        bool _operand = false;
        bool _operands_only = false;
    };
}
