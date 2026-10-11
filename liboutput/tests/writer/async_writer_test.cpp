#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "output/sink/FileSink.h"
#include "output/writer/AsyncWriter.h"

namespace {
    using scoof::output::AsyncWriter;
    using scoof::output::AsyncWriterOptions;
    using namespace std::chrono_literals;

    // A file name in the temporary directory no other run of the test will use at once.
    std::filesystem::path temp_path(const std::string_view stem, const std::string_view extension) {
        return std::filesystem::temp_directory_path() / std::format("{}_{:08x}{}", stem, std::random_device{}(), extension);
    }

    // All of the file at `path`, closed again so that it can be removed (Windows refuses to while it is open).
    std::string read_file(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    // What a CaptureSink saw; shared, so that it outlives the writer that owns the sink.
    struct Captured final {
        std::mutex mutex;
        std::string text;
        int batches = 0;
        int flushes = 0;
        std::atomic<bool> blocked{false}; // write() waits while set

        std::vector<std::string> lines() {
            const std::lock_guard lock(mutex);
            std::vector<std::string> out;
            std::istringstream stream(text);
            for (std::string line; std::getline(stream, line);) {
                out.push_back(line);
            }
            return out;
        }
    };

    class CaptureSink final: public scoof::output::Sink {
    public:
        explicit CaptureSink(std::shared_ptr<Captured> captured):
            _captured(std::move(captured)) {}

        void write(const std::string_view batch) override {
            while (_captured->blocked.load()) {
                std::this_thread::sleep_for(1ms);
            }
            const std::lock_guard lock(_captured->mutex);
            _captured->text.append(batch);
            ++_captured->batches;
        }

        void flush() override {
            const std::lock_guard lock(_captured->mutex);
            ++_captured->flushes;
        }

    private:
        std::shared_ptr<Captured> _captured;
    };

    std::unique_ptr<CaptureSink> sink(const std::shared_ptr<Captured>& captured) {
        return std::make_unique<CaptureSink>(captured);
    }
}

TEST(AsyncWriterTest, RecordsOfOneThreadAreWrittenInOrder) {
    const auto captured = std::make_shared<Captured>();
    AsyncWriter writer(sink(captured));
    for (int i = 0; i < 10000; ++i) {
        ASSERT_TRUE(writer.write(std::to_string(i) + "\n"));
    }
    writer.flush();
    const auto lines = captured->lines();
    ASSERT_EQ(lines.size(), 10000u);
    for (int i = 0; i < 10000; ++i) {
        ASSERT_EQ(lines[static_cast<std::size_t>(i)], std::to_string(i));
    }
    EXPECT_EQ(writer.written(), 10000u);
    EXPECT_EQ(writer.dropped(), 0u);
    EXPECT_GE(captured->flushes, 1);
}

TEST(AsyncWriterTest, EachThreadKeepsItsOwnOrder) {
    const auto captured = std::make_shared<Captured>();
    AsyncWriter writer(sink(captured));
    constexpr int THREADS = 4;
    constexpr int EACH = 5000;
    std::vector<std::jthread> threads;
    for (int t = 0; t < THREADS; ++t) {
        threads.emplace_back([&writer, t] {
            for (int i = 0; i < EACH; ++i) {
                while (!writer.write(std::to_string(t) + " " + std::to_string(i) + "\n")) {
                    std::this_thread::yield();
                }
            }
        });
    }
    threads.clear();
    writer.flush();

    std::vector<int> next(THREADS, 0);
    for (const auto& line: captured->lines()) {
        const int t = line[0] - '0';
        ASSERT_EQ(std::stoi(line.substr(2)), next[static_cast<std::size_t>(t)]++);
    }
    for (const int count: next) {
        EXPECT_EQ(count, EACH);
    }
}

TEST(AsyncWriterTest, FullRingDropsAndCountsRatherThanWaits) {
    const auto captured = std::make_shared<Captured>();
    captured->blocked = true; // the sink hangs, as a stalled disk would
    AsyncWriter writer(sink(captured), {.ring_capacity = 256});
    // The first records go into the ring and are drained into the hanging sink's batch; then the
    // ring fills, and write() refuses at once.
    int accepted = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) {
        accepted += writer.write("0123456789012345678901234567890\n") ? 1 : 0;
    }
    EXPECT_LT(std::chrono::steady_clock::now() - start, 100ms) << "write() waited";
    EXPECT_LT(accepted, 1000);
    EXPECT_EQ(writer.dropped(), static_cast<std::uint64_t>(1000 - accepted));

    captured->blocked = false;
    writer.flush();
    EXPECT_EQ(captured->lines().size(), static_cast<std::size_t>(accepted));
}

TEST(AsyncWriterTest, TooLongRecordsAreDropped) {
    const auto captured = std::make_shared<Captured>();
    AsyncWriter writer(sink(captured), {.ring_capacity = 1024});
    EXPECT_EQ(writer.max_record(), 508u);
    EXPECT_FALSE(writer.write(std::string(509, 'x')));
    EXPECT_TRUE(writer.write(std::string(508, 'x')));
    EXPECT_EQ(writer.dropped(), 1u);
}

TEST(AsyncWriterTest, DestroyingTheWriterWritesEverything) {
    const auto captured = std::make_shared<Captured>();
    {
        AsyncWriter writer(sink(captured));
        for (int i = 0; i < 1000; ++i) {
            writer.write("line\n");
        }
    }
    EXPECT_EQ(captured->lines().size(), 1000u);
    EXPECT_GE(captured->flushes, 1);
}

TEST(AsyncWriterTest, WritersComingAndGoingOnOneThreadNeverMixUp) {
    // Each writer may well be made where the last one was; the thread's cache must not take one
    // for the other.
    for (int i = 0; i < 200; ++i) {
        const auto captured = std::make_shared<Captured>();
        {
            AsyncWriter writer(sink(captured));
            writer.prepare();
            ASSERT_TRUE(writer.write(std::to_string(i) + "\n"));
        }
        ASSERT_EQ(captured->lines(), (std::vector<std::string>{std::to_string(i)})) << i;
    }
}

TEST(AsyncWriterTest, TwoWritersOnOneThreadAreIndependent) {
    const auto first = std::make_shared<Captured>();
    const auto second = std::make_shared<Captured>();
    AsyncWriter a(sink(first));
    AsyncWriter b(sink(second));
    a.write("a\n");
    b.write("b\n");
    a.flush();
    b.flush();
    EXPECT_EQ(first->lines(), (std::vector<std::string>{"a"}));
    EXPECT_EQ(second->lines(), (std::vector<std::string>{"b"}));
}

TEST(FileSinkTest, AppendsToTheFile) {
    const auto path = temp_path("liboutput_file_sink", ".log");
    std::filesystem::remove(path);
    {
        auto file = scoof::output::FileSink::open(path);
        ASSERT_TRUE(file) << file.error().message();
        AsyncWriter writer(std::move(*file));
        writer.write("first\n");
    }
    {
        AsyncWriter writer(std::move(*scoof::output::FileSink::open(path)));
        writer.write("second\n");
    }
    const std::string content = read_file(path);
    EXPECT_EQ(content, "first\nsecond\n");
    std::filesystem::remove(path);
}

TEST(FileSinkTest, TruncateStartsTheFileEmpty) {
    const auto path = temp_path("liboutput_truncate", ".log");
    std::ofstream(path) << "old content\n";
    {
        AsyncWriter writer(std::move(*scoof::output::FileSink::open(path, scoof::output::FileMode::Truncate)));
        writer.write("new\n");
    }
    const std::string content = read_file(path);
    EXPECT_EQ(content, "new\n");
    std::filesystem::remove(path);
}

TEST(AsyncWriterTest, PartsOfARecordAreWrittenTogether) {
    const auto captured = std::make_shared<Captured>();
    AsyncWriter writer(sink(captured), {.ring_capacity = 1024});
    const std::array<std::string_view, 3> parts{"head:", "", "body\n"};
    ASSERT_TRUE(writer.write(parts));
    const std::string long_part(508, 'y');
    const std::array<std::string_view, 2> too_long{std::string_view("x"), std::string_view(long_part)};
    EXPECT_FALSE(writer.write(too_long)); // 509 bytes together, over the most
    writer.flush();
    EXPECT_EQ(captured->lines(), (std::vector<std::string>{"head:body"}));
    EXPECT_EQ(writer.dropped(), 1u);
}

TEST(FileSinkTest, OpeningWhereItCannotIsAnError) {
    const auto file = scoof::output::FileSink::open("/nonexistent-directory/x.log");
    ASSERT_FALSE(file);
    EXPECT_EQ(file.error(), std::errc::no_such_file_or_directory);
}
