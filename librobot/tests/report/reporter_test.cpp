// Tests for the reporters: that a line is formatted only when wanted, and kept or printed by
// its level.

#include <gtest/gtest.h>

#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "robot/report/ConsoleReporter.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "robot/report/Reporter.h"

namespace {
    using scoof::robot::ConsoleReporter;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::Reporter;

    // Wants only what is at least `least`, and keeps what it is given to write.
    class Counting final: public Reporter {
    public:
        explicit Counting(const ReportLevel least):
            _least(least) {}

        [[nodiscard]]
        bool wants(const ReportLevel level) const noexcept override {
            return level >= _least;
        }

        void write(ReportLevel, const std::string_view line) override {
            written.emplace_back(line);
        }

        std::vector<std::string> written;

    private:
        ReportLevel _least;
    };

    // Formats as "counted", counting how often it is asked to.
    struct Counted final {
        int* formatted;
    };
}

template<>
struct std::formatter<Counted>: std::formatter<std::string_view> {
    auto format(const Counted& value, std::format_context& context) const {
        ++*value.formatted;
        return std::formatter<std::string_view>::format("counted", context);
    }
};

TEST(ReporterTest, ALineNoOneWantsIsNeverFormatted) {
    Counting reporter(ReportLevel::info);
    int formatted = 0;
    reporter.detail("bar {}", Counted{&formatted});
    EXPECT_EQ(formatted, 0);
    EXPECT_TRUE(reporter.written.empty());

    reporter.info("order {}", Counted{&formatted});
    reporter.error("failed {}", Counted{&formatted});
    EXPECT_EQ(formatted, 2);
    EXPECT_EQ(reporter.written, (std::vector<std::string>{"order counted", "failed counted"}));
}

TEST(ReporterTest, TheRecordingOneKeepsEveryLineByLevel) {
    RecordingReporter said;
    said.detail("bar {}", 1);
    said.info("bought {}", "0.5");
    said.error("refused");
    said.detail("bar {}", 2);

    EXPECT_EQ(said.lines(), (std::vector<std::string>{"bar 1", "bought 0.5", "refused", "bar 2"}));
    EXPECT_EQ(said.lines(ReportLevel::detail), (std::vector<std::string>{"bar 1", "bar 2"}));
    EXPECT_TRUE(said.said(ReportLevel::info, "bought"));
    EXPECT_FALSE(said.said(ReportLevel::error, "bought"));
}

TEST(ReporterTest, TheConsoleOneWantsItsLevelAndAbove) {
    const ConsoleReporter quiet;
    EXPECT_FALSE(quiet.wants(ReportLevel::detail));
    EXPECT_TRUE(quiet.wants(ReportLevel::info));
    EXPECT_TRUE(quiet.wants(ReportLevel::error));

    const ConsoleReporter all(ReportLevel::detail);
    EXPECT_TRUE(all.wants(ReportLevel::detail));
}

TEST(ReportLevelTest, NamesEachLevel) {
    EXPECT_EQ(to_string(ReportLevel::detail), "detail");
    EXPECT_EQ(std::format("[{:<6}]", ReportLevel::info), "[info  ]");
    EXPECT_EQ(std::format("{}", ReportLevel::error), "error");
}
