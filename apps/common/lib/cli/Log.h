#pragma once

#include <functional>
#include <string_view>

namespace scoof::cli {
    // Where a program's run says what it does, a line at a time: the program decides where that
    // goes (console_log()), a test keeps it. Either may be empty, for lines no one reads, which
    // info_line() and error_line() then drop; called on the thread of what speaks, as the loop's.
    struct Log final {
        std::function<void(std::string_view line)> info{};
        // What went wrong, and what looks wrong.
        std::function<void(std::string_view line)> error{};

        void info_line(const std::string_view line) const {
            if (info) {
                info(line);
            }
        }

        void error_line(const std::string_view line) const {
            if (error) {
                error(line);
            }
        }
    };
}
