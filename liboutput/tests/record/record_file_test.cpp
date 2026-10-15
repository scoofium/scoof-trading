#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "output/details/RecordFormat.h"
#include "output/record/RecordReadErrc.h"
#include "output/record/RecordReadStatus.h"
#include "output/record/RecordReader.h"
#include "output/record/RecordWriter.h"

namespace {
    using scoof::output::RecordReadErrc;
    using scoof::output::RecordReadStatus;
    using scoof::output::RecordReader;
    using scoof::output::RecordWriter;

    // A file name in the temporary directory no other run of the test will use at once.
    std::filesystem::path temp_path(const std::string_view stem, const std::string_view extension) {
        return std::filesystem::temp_directory_path() / std::format("{}_{:08x}{}", stem, std::random_device{}(), extension);
    }

    class RecordFileTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove(path);
        }

        std::unique_ptr<RecordWriter> create(const scoof::output::AsyncWriterOptions options = {}) {
            auto writer = RecordWriter::create(path, options);
            EXPECT_TRUE(writer) << writer.error().message();
            return writer ? std::move(*writer) : nullptr;
        }

        // Every record, and how the reading ended.
        std::pair<std::vector<std::string>, RecordReadStatus> read_all() {
            auto reader = RecordReader::open(path);
            EXPECT_TRUE(reader);
            std::vector<std::string> records;
            if (!reader) {
                return {records, RecordReadStatus::Corrupt};
            }
            while (const auto record = reader->next()) {
                records.emplace_back(*record);
            }
            EXPECT_EQ(reader->count(), records.size());
            return {records, reader->status()};
        }

        void write_raw(const std::string& bytes) {
            std::ofstream(path, std::ios::binary) << bytes;
        }

        std::filesystem::path path = temp_path("liboutput_records", ".rec");
    };
}

TEST_F(RecordFileTest, RecordsOfAnyBytesComeBackAsWritten) {
    const std::vector<std::string> payloads{
        "quote BTCUSDT 65000.5",
        "",                                     // empty
        std::string("bin\0ary\n\xff\x01", 11),  // zeros, newlines, high bytes
        std::string(5000, 'x'),
    };
    {
        auto writer = create();
        for (const auto& payload: payloads) {
            ASSERT_TRUE(writer->write(payload));
        }
    }
    const auto [records, status] = read_all();
    EXPECT_EQ(records, payloads);
    EXPECT_EQ(status, RecordReadStatus::Ended);
}

TEST_F(RecordFileTest, AnEmptyFileHasOnlyItsHeader) {
    create().reset();
    EXPECT_EQ(std::filesystem::file_size(path), scoof::output::details::record_format::HEADER_SIZE);
    const auto [records, status] = read_all();
    EXPECT_TRUE(records.empty());
    EXPECT_EQ(status, RecordReadStatus::Ended);
}

TEST_F(RecordFileTest, CreatingStartsAnew) {
    create()->write("first file");
    create()->write("second file");
    EXPECT_EQ(read_all().first, (std::vector<std::string>{"second file"}));
}

TEST_F(RecordFileTest, EachThreadsRecordsKeepTheirOrder) {
    constexpr int THREADS = 4;
    constexpr int EACH = 20000;
    {
        auto writer = create();
        std::vector<std::jthread> threads;
        for (int t = 0; t < THREADS; ++t) {
            threads.emplace_back([&writer, t] {
                writer->prepare();
                for (int i = 0; i < EACH; ++i) {
                    const std::string payload = std::to_string(t) + ":" + std::to_string(i);
                    while (!writer->write(payload)) {
                        std::this_thread::yield();
                    }
                }
            });
        }
    }
    const auto [records, status] = read_all();
    ASSERT_EQ(records.size(), static_cast<std::size_t>(THREADS * EACH));
    std::vector<int> next(THREADS, 0);
    for (const auto& record: records) {
        const int t = record[0] - '0';
        ASSERT_EQ(std::stoi(record.substr(2)), next[static_cast<std::size_t>(t)]++);
    }
    EXPECT_EQ(status, RecordReadStatus::Ended);
}

TEST_F(RecordFileTest, PayloadsOverTheMostAreDropped) {
    auto writer = create({.ring_capacity = 1024});
    EXPECT_EQ(writer->max_payload(), 504u);
    EXPECT_TRUE(writer->write(std::string(504, 'x')));
    EXPECT_FALSE(writer->write(std::string(505, 'x')));
    EXPECT_EQ(writer->dropped(), 1u);
}

TEST_F(RecordFileTest, AFileCutShortKeepsItsWholeRecords) {
    {
        auto writer = create();
        writer->write("whole one");
        writer->write("whole two");
        writer->write("cut short");
    }
    // As if the process died mid-write: the last record's end is lost.
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 3);
    const auto [records, status] = read_all();
    EXPECT_EQ(records, (std::vector<std::string>{"whole one", "whole two"}));
    EXPECT_EQ(status, RecordReadStatus::Truncated);

    // Cut inside a length too.
    std::filesystem::resize_file(path, scoof::output::details::record_format::HEADER_SIZE + 2);
    EXPECT_EQ(read_all().second, RecordReadStatus::Truncated);
}

TEST_F(RecordFileTest, AnImpossibleLengthIsCorrupt) {
    const auto header = scoof::output::details::record_format::header();
    write_raw(std::string(header.data(), header.size()) + std::string("\xff\xff\xff\x7f", 4) + "x");
    const auto [records, status] = read_all();
    EXPECT_TRUE(records.empty());
    EXPECT_EQ(status, RecordReadStatus::Corrupt);
}

TEST_F(RecordFileTest, OtherFilesAreRefused) {
    write_raw("not a record file at all");
    EXPECT_EQ(RecordReader::open(path).error().errc, RecordReadErrc::not_a_record_file);

    auto header = scoof::output::details::record_format::header();
    header[8] = 2; // version 2
    write_raw(std::string(header.data(), header.size()));
    EXPECT_EQ(RecordReader::open(path).error().errc, RecordReadErrc::unsupported_version);

    const auto missing = RecordReader::open("/nonexistent-directory/x.rec");
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().errc, RecordReadErrc::open_failed);
    EXPECT_EQ(missing.error().cause, std::errc::no_such_file_or_directory);
}

TEST_F(RecordFileTest, ReadingPastTheEndStaysEnded) {
    create()->write("only");
    auto reader = RecordReader::open(path);
    ASSERT_TRUE(reader);
    EXPECT_EQ(reader->next(), "only");
    EXPECT_FALSE(reader->next());
    EXPECT_FALSE(reader->next());
    EXPECT_EQ(reader->status(), RecordReadStatus::Ended);
}

TEST(RecordNames, NameEachValue) {
    EXPECT_EQ(to_string(RecordReadErrc::not_a_record_file), "not a record file");
    EXPECT_EQ(to_string(RecordReadErrc::unsupported_version), "unsupported version");
    EXPECT_EQ(to_string(RecordReadStatus::Truncated), "truncated");
    EXPECT_EQ(to_string(RecordReadStatus::Ended), "ended");
}
