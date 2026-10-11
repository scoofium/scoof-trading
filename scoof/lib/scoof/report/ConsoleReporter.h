#pragma once

#include <string_view>

#include "scoof/report/ReportLevel.h"
#include "scoof/report/Reporter.h"

namespace scoof::robot {
    // Prints the lines of `least` and above: errors to the standard error, the rest to the
    // standard output, each as it comes.
    class ConsoleReporter final: public Reporter {
    public:
        explicit ConsoleReporter(const ReportLevel least = ReportLevel::info) noexcept:
            _least(least) {}

        [[nodiscard]]
        bool wants(const ReportLevel level) const noexcept override {
            return level >= _least;
        }

        void write(ReportLevel level, std::string_view line) override;

    private:
        ReportLevel _least;
    };
}
