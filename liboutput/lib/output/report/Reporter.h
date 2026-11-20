#pragma once

#include <format>
#include <string_view>
#include <utility>

#include "output/report/ReportLevel.h"

namespace scoof::output {
    // Where a program and what it runs say what they do (the robot and its strategies, the
    // collector, the downloader): to the console when a program runs them, to a list when a test
    // does, nowhere when no one reads. They never print themselves, so that what runs them
    // decides what is shown, and a test can read what was said.
    //
    // detail(), info() and error() take a format string, which is formatted only if the line
    // is wanted: a line no one reads costs a call.
    class Reporter {
    public:
        virtual ~Reporter() = default;

        // Whether lines of `level` are kept at all.
        [[nodiscard]]
        virtual bool wants(ReportLevel level) const noexcept = 0;

        // Takes `line`, whole, without its newline.
        virtual void write(ReportLevel level, std::string_view line) = 0;

        template<typename... Args>
        void detail(const std::format_string<Args...> format, Args&&... args) {
            say(ReportLevel::detail, format, std::forward<Args>(args)...);
        }

        template<typename... Args>
        void info(const std::format_string<Args...> format, Args&&... args) {
            say(ReportLevel::info, format, std::forward<Args>(args)...);
        }

        template<typename... Args>
        void error(const std::format_string<Args...> format, Args&&... args) {
            say(ReportLevel::error, format, std::forward<Args>(args)...);
        }

    private:
        template<typename... Args>
        void say(const ReportLevel level, const std::format_string<Args...> format, Args&&... args) {
            if (wants(level)) {
                write(level, std::format(format, std::forward<Args>(args)...));
            }
        }
    };
}
