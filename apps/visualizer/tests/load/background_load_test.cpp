#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>

#include "visualizer/VisualizerError.h"
#include "visualizer/load/BackgroundLoad.h"
#include "visualizer/load/LoadProgress.h"

namespace {
    using namespace scoof::visualizer;
    using namespace std::chrono_literals;

    // What `load` came to, waited for some seconds at most.
    template<typename T>
    [[nodiscard]]
    std::optional<typename BackgroundLoad<T>::Result> wait_for(BackgroundLoad<T>& load) {
        const auto give_up = std::chrono::steady_clock::now() + 20s;
        std::optional<typename BackgroundLoad<T>::Result> result;
        while (!result && std::chrono::steady_clock::now() < give_up) {
            result = load.take();
            std::this_thread::sleep_for(1ms);
        }
        return result;
    }
}

TEST(LoadProgressTest, WhoeverWaitsIsToldEverySoMany) {
    int told = 0;
    LoadProgress progress([&told] { ++told; }, 3);
    for (int i = 0; i < 7; ++i) {
        progress.add();
    }
    EXPECT_EQ(progress.count(), 7u);
    EXPECT_EQ(told, 2); // at 3 and 6

    // None to tell is nothing; every 0 is every one.
    LoadProgress silent;
    silent.add();
    silent.notify();
    EXPECT_EQ(silent.count(), 1u);
    int each = 0;
    LoadProgress every_one([&each] { ++each; }, 0);
    every_one.add();
    every_one.add();
    EXPECT_EQ(each, 2);
}

TEST(BackgroundLoadTest, WhatItCameToIsGivenOnce) {
    BackgroundLoad<std::string> load([](std::stop_token, LoadProgress& progress) -> BackgroundLoad<std::string>::Result {
        progress.add();
        progress.add();
        return std::string("loaded");
    });

    const auto result = wait_for(load);

    ASSERT_TRUE(result);
    ASSERT_TRUE(*result);
    EXPECT_EQ(**result, "loaded");
    EXPECT_EQ(load.count(), 2u);
    EXPECT_FALSE(load.take());
}

TEST(BackgroundLoadTest, WhyItFailedIsGiven) {
    BackgroundLoad<int> load([](std::stop_token, LoadProgress&) -> BackgroundLoad<int>::Result {
        return std::unexpected(VisualizerError{VisualizerErrc::no_data, "nothing there"});
    });

    const auto result = wait_for(load);

    ASSERT_TRUE(result);
    ASSERT_FALSE(*result);
    EXPECT_EQ(result->error().errc, VisualizerErrc::no_data);
    EXPECT_EQ(result->error().detail, "nothing there");
}

TEST(BackgroundLoadTest, WhoeverWaitsIsToldAsItGoesAndOnceItIsIn) {
    std::atomic<int> told{0};
    // More than LoadProgress::EVERY read: told once of them, and once of it being in.
    BackgroundLoad<int> load(
        [](std::stop_token, LoadProgress& progress) -> BackgroundLoad<int>::Result {
            for (std::uint64_t i = 0; i < LoadProgress::EVERY + 1; ++i) {
                progress.add();
            }
            return 1;
        },
        [&told] { ++told; });

    const auto result = wait_for(load);

    ASSERT_TRUE(result);
    EXPECT_EQ(told.load(), 2);
    EXPECT_EQ(load.count(), LoadProgress::EVERY + 1);
}

TEST(BackgroundLoadTest, ItIsInByTheTimeWhoeverWaitsIsTold) {
    std::atomic<bool> told{false};
    BackgroundLoad<int> load([](std::stop_token, LoadProgress&) -> BackgroundLoad<int>::Result { return 7; }, [&told] { told = true; });

    const auto give_up = std::chrono::steady_clock::now() + 20s;
    while (!told && std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(1ms);
    }

    ASSERT_TRUE(told);
    const auto result = load.take(); // at once, with no waiting: it was in before it was told
    ASSERT_TRUE(result);
    EXPECT_EQ(**result, 7);
}

TEST(BackgroundLoadTest, DestroyedItStopsTheLoad) {
    std::atomic<bool> stopped{false};
    {
        const BackgroundLoad<int> load([&stopped](const std::stop_token stop, LoadProgress&) -> BackgroundLoad<int>::Result {
            while (!stop.stop_requested()) {
                std::this_thread::sleep_for(1ms);
            }
            stopped = true;
            return std::unexpected(VisualizerError{VisualizerErrc::cancelled, "stopped"});
        });
        std::this_thread::sleep_for(10ms);
    } // waits for its thread
    EXPECT_TRUE(stopped);
}
