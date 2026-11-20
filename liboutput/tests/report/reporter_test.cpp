// Tests for the reporters: that a line is formatted only when wanted, kept or printed by its
// level, and stamped when asked.

#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <memory>
#include <mutex>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

#include "output/report/AsyncReporter.h"
#include "output/report/ConsoleReporter.h"
#include "output/report/RecordingReporter.h"
#include "output/report/ReportLevel.h"
#include "output/report/Reporter.h"
#include "output/report/StampedLine.h"
#include "output/sink/Sink.h"

namespace {
    using scoof::output::AsyncReporter;
    using scoof::output::ConsoleReporter;
    using scoof::output::RecordingReporter;
    using scoof::output::ReportLevel;
    using scoof::output::Reporter;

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

TEST(ReporterTest, StampedConsoleLinesAreStampedToTheSecondUtc) {
    using namespace std::chrono;
    const auto now = sys_days(2026y / November / 1d) + 10h + 2min + 3s + 999ms;
    EXPECT_EQ(scoof::output::stamped_line(now, "recording trades"), "2026-11-01 10:02:03 recording trades");
}

TEST(ReportLevelTest, NamesEachLevel) {
    EXPECT_EQ(to_string(ReportLevel::detail), "detail");
    EXPECT_EQ(std::format("[{:<6}]", ReportLevel::info), "[info  ]");
    EXPECT_EQ(std::format("{}", ReportLevel::error), "error");
}

namespace {
    // Keeps what the writer's thread hands it, for the test's thread to read.
    class Collected final {
    public:
        void add(const std::string_view batch) {
            const std::lock_guard lock(_mutex);
            _text += batch;
        }

        [[nodiscard]]
        std::string text() const {
            const std::lock_guard lock(_mutex);
            return _text;
        }

    private:
        mutable std::mutex _mutex;
        std::string _text;
    };

    class CollectingSink final: public scoof::output::Sink {
    public:
        explicit CollectingSink(Collected& into):
            _into(into) {}

        void write(const std::string_view batch) override {
            _into.add(batch);
        }

    private:
        Collected& _into;
    };
}

TEST(AsyncReporterTest, LinesOfItsLevelReachTheSinkInOrder) {
    Collected collected;
    AsyncReporter reporter(std::make_unique<CollectingSink>(collected), {.least = ReportLevel::info});
    reporter.detail("not wanted");
    reporter.info("first {}", 1);
    reporter.info("second");
    reporter.flush();
    EXPECT_EQ(collected.text(), "first 1\nsecond\n");
    EXPECT_FALSE(reporter.wants(ReportLevel::detail));
    EXPECT_EQ(reporter.dropped(), 0u);
}

TEST(AsyncReporterTest, ErrorsGoToTheSinkOnlyIfAsked) {
    // They go to the standard error at once either way.
    Collected console;
    {
        AsyncReporter reporter(std::make_unique<CollectingSink>(console), {});
        reporter.info("fine");
        reporter.error("wrong");
    }
    EXPECT_EQ(console.text(), "fine\n"); // an error would show twice on a terminal

    Collected log;
    {
        AsyncReporter reporter(std::make_unique<CollectingSink>(log), {.errors = AsyncReporter::Errors::stderr_and_sink});
        reporter.info("fine");
        reporter.error("wrong");
    } // destroying it writes out what is left
    EXPECT_EQ(log.text(), "fine\nwrong\n"); // a log holds them all
}

TEST(AsyncReporterTest, AStampedLineHasItsTimeAndLevel) {
    Collected log;
    AsyncReporter reporter(std::make_unique<CollectingSink>(log), {.least = ReportLevel::detail, .errors = AsyncReporter::Errors::stderr_and_sink, .stamped = true});
    reporter.detail("a bar");
    reporter.error("a failure");
    reporter.flush();
    const std::regex stamped(R"(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z detail a bar\n\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z error  a failure\n)");
    EXPECT_TRUE(std::regex_match(log.text(), stamped)) << log.text();
}

TEST(AsyncReporterTest, WhatTheWriterHasNoRoomForIsDroppedNotWaitedFor) {
    Collected collected;
    // A ring of 64 bytes, and a writer that takes its time to come back to it.
    AsyncReporter reporter(std::make_unique<CollectingSink>(collected), {.writer = {.ring_capacity = 64, .idle_sleep = std::chrono::milliseconds(50)}});
    for (int i = 0; i < 20; ++i) {
        reporter.info("a line of some length, {}", i);
    }
    EXPECT_GT(reporter.dropped(), 0u);
    reporter.flush();
    EXPECT_FALSE(collected.text().empty());
}
