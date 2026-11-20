#pragma once

#include <cstdint>
#include <string_view>

#include "output/report/ReportLevel.h"
#include "output/report/Reporter.h"

namespace scoof::output {
    // Prints the lines of `least` and above: errors to the standard error, the rest to the
    // standard output, each as it comes, flushed, so that a log of a run's output has its lines
    // when they happened and in their order.
    //
    // Use it on any thread, one at a time: the standard streams are shared by the process.
    class ConsoleReporter final: public Reporter {
    public:
        enum class Stamps: std::uint8_t {
            none,    // the lines alone, as a robot run at a terminal shows them
            stamped, // each after the UTC time it was written at, as stamped_line() has it
        };

        explicit ConsoleReporter(const ReportLevel least = ReportLevel::info, const Stamps stamps = Stamps::none) noexcept:
            _least(least),
            _stamps(stamps) {}

        [[nodiscard]]
        bool wants(const ReportLevel level) const noexcept override {
            return level >= _least;
        }

        void write(ReportLevel level, std::string_view line) override;

    private:
        ReportLevel _least;
        Stamps _stamps;
    };
}
