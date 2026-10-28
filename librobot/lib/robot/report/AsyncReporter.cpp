#include "robot/report/AsyncReporter.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <format>
#include <print>
#include <utility>

namespace scoof::robot {
    AsyncReporter::AsyncReporter(std::unique_ptr<output::Sink> sink, Options options):
        _options(std::move(options)),
        _writer(std::move(sink), _options.writer) {
        _writer.prepare();
    }

    AsyncReporter::~AsyncReporter() {
        _writer.flush();
        if (const std::uint64_t lost = _writer.dropped(); lost != 0) {
            std::println(stderr, "{} report lines were dropped, the output being too far behind", lost);
        }
    }

    void AsyncReporter::write(const ReportLevel level, const std::string_view line) {
        if (!wants(level)) {
            return;
        }
        if (level == ReportLevel::error) {
            std::println(stderr, "{}", line);
            std::fflush(stderr);
            if (_options.errors == Errors::stderr_only) {
                return;
            }
        }
        // Dropped, if it is, as the writer counts it: nothing to do here but go on.
        if (_options.stamped) {
            // In a buffer of its own, so that a stamped line allocates nothing either.
            const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
            std::array<char, 48> stamp{};
            const auto end = std::format_to_n(stamp.data(), stamp.size(), "{:%FT%T}Z {:<6} ", now, to_string(level)).out;
            const std::array<std::string_view, 3> parts{std::string_view(stamp.data(), end), line, "\n"};
            static_cast<void>(_writer.write(parts));
        } else {
            const std::array<std::string_view, 2> parts{line, "\n"};
            static_cast<void>(_writer.write(parts));
        }
    }

    void AsyncReporter::flush() {
        _writer.flush();
    }
}
