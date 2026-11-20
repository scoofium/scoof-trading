#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "output/report/ReportLevel.h"
#include "output/report/Reporter.h"

namespace scoof::output {
    // Keeps every line it is given, in order, for a test to read.
    class RecordingReporter final: public Reporter {
    public:
        [[nodiscard]]
        bool wants(ReportLevel) const noexcept override {
            return true;
        }

        void write(const ReportLevel level, const std::string_view line) override {
            _levels.push_back(level);
            _lines.emplace_back(line);
        }

        // Every line, of any level.
        [[nodiscard]]
        const std::vector<std::string>& lines() const noexcept {
            return _lines;
        }

        // The lines of `level` alone.
        [[nodiscard]]
        std::vector<std::string> lines(const ReportLevel level) const {
            std::vector<std::string> out;
            for (std::size_t i = 0; i < _lines.size(); ++i) {
                if (_levels[i] == level) {
                    out.push_back(_lines[i]);
                }
            }
            return out;
        }

        // Whether a line of `level` holds `text`.
        [[nodiscard]]
        bool said(const ReportLevel level, const std::string_view text) const {
            for (std::size_t i = 0; i < _lines.size(); ++i) {
                if (_levels[i] == level && _lines[i].find(text) != std::string::npos) {
                    return true;
                }
            }
            return false;
        }

    private:
        std::vector<ReportLevel> _levels;
        std::vector<std::string> _lines;
    };
}
