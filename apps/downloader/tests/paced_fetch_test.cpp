// Tests for paced_fetch(): the requests of a RestFetch kept apart in time, and in order.

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <expected>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "adapter/common/rest/RestFetch.h"
#include "connect/https/error/HttpsFailure.h"
#include "connect/io/IOContext.h"
#include "downloader/PacedFetch.h"

namespace {
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::RestFetch;
    using scoof::downloader::paced_fetch;

    // A request as the fetch underneath was given it.
    struct Sent final {
        std::string target;
        Clock::time_point at;
    };

    class PacedFetchTest: public testing::Test {
    protected:
        // A fetch that notes what it is given, answers it at once with a failure, as what the
        // answer is does not matter here, and stops the loop at the `expected`th.
        RestFetch noting(const std::size_t expected) {
            return [this, expected](std::string target, FetchHandler handler) {
                sent.push_back(Sent{std::move(target), Clock::now()});
                handler(std::unexpected(scoof::https::HttpsFailure{}));
                if (sent.size() == expected) {
                    context.stop();
                }
            };
        }

        scoof::io::IOContext context;
        std::vector<Sent> sent;
        int answered = 0;
    };
}

TEST_F(PacedFetchTest, RequestsAreSentInOrderAtLeastTheGapApart) {
    const auto fetch = paced_fetch(context, noting(3), 20ms);
    for (const char* target: {"/a", "/b", "/c"}) {
        fetch(target, [this](const scoof::https::HttpsResult&) { ++answered; });
    }
    context.run();

    ASSERT_EQ(sent.size(), 3u);
    EXPECT_EQ(sent[0].target, "/a");
    EXPECT_EQ(sent[1].target, "/b");
    EXPECT_EQ(sent[2].target, "/c");
    EXPECT_GE(sent[1].at - sent[0].at, 20ms);
    EXPECT_GE(sent[2].at - sent[1].at, 20ms);
    EXPECT_EQ(answered, 3) << "each handler reaches the fetch underneath";
}

TEST_F(PacedFetchTest, TheFirstGoesAtOnce) {
    const auto fetch = paced_fetch(context, noting(1), 1h);
    fetch("/a", [](const scoof::https::HttpsResult&) {});
    EXPECT_EQ(sent.size(), 1u) << "without running the loop";
}

TEST_F(PacedFetchTest, AnAskFromTheAnswerToTheLastWaitsItsTurnToo) {
    // As a venue's history asks for its next page.
    const auto fetch = paced_fetch(context, noting(2), 20ms);
    fetch("/a", [&fetch](const scoof::https::HttpsResult&) {
        fetch("/b", [](const scoof::https::HttpsResult&) {});
    });
    EXPECT_EQ(sent.size(), 1u) << "the second waits";
    context.run();

    ASSERT_EQ(sent.size(), 2u);
    EXPECT_EQ(sent[1].target, "/b");
    EXPECT_GE(sent[1].at - sent[0].at, 20ms);
}

TEST_F(PacedFetchTest, AQuietSpellLongerThanTheGapNeedsNoWait) {
    const auto fetch = paced_fetch(context, noting(2), 1ms);
    fetch("/a", [](const scoof::https::HttpsResult&) {});
    const auto until = Clock::now() + 5ms;
    while (Clock::now() < until) {
    }
    fetch("/b", [](const scoof::https::HttpsResult&) {});
    EXPECT_EQ(sent.size(), 2u) << "without running the loop";
}

TEST_F(PacedFetchTest, NoGapLeavesTheFetchAsItIs) {
    const auto fetch = paced_fetch(context, noting(2), 0ms);
    fetch("/a", [](const scoof::https::HttpsResult&) {});
    fetch("/b", [](const scoof::https::HttpsResult&) {});
    EXPECT_EQ(sent.size(), 2u) << "without running the loop";
}

TEST_F(PacedFetchTest, WhatIsWaitingIsForgottenWithTheFetch) {
    {
        const auto fetch = paced_fetch(context, noting(99), 1h);
        fetch("/a", [](const scoof::https::HttpsResult&) {});
        fetch("/b", [](const scoof::https::HttpsResult&) {});
        ASSERT_EQ(sent.size(), 1u);
    }
    // What runs is the cancelled timer's own handler, which does nothing: how many is not the point.
    static_cast<void>(context.poll());
    EXPECT_EQ(sent.size(), 1u);
}
