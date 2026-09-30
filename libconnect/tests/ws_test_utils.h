#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "ws/WSClient.h"

namespace scoof::ws::test {
    constexpr auto DEADLINE = std::chrono::seconds(30);

    // What the callbacks saw.
    struct Recorder final {
        int opens{};
        int closes{};
        std::error_code close_error; // close_info.error, for brevity
        WSCloseInfo close_info;
        std::vector<std::string> messages;

        // Callbacks that only record; `on_message` also runs `react` after recording.
        WSCallbacks callbacks(std::function<void(std::string_view)> react = {}) {
            return {
                .on_open = [this] { ++opens; },
                .on_message = [this, react = std::move(react)](const std::string_view message) {
                    messages.emplace_back(message);
                    if (react) {
                        react(message);
                    }
                },
                .on_close = [this](const WSCloseInfo& info) {
                    ++closes;
                    close_error = info.error;
                    close_info = info;
                },
            };
        }
    };

    // Runs the loop, stopping it if the connection has not ended within `deadline`.
    inline void run_with_deadline(const WSClient& client, const std::chrono::milliseconds deadline = DEADLINE) {
        std::jthread watchdog([&client, deadline](const std::stop_token& stop) {
            std::mutex mutex;
            std::condition_variable_any cv;
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, stop, deadline, [&stop] { return stop.stop_requested(); })) {
                client.stop();
            }
        });
        client.run();
    }

    inline WSClient connect_or_throw(std::expected<WSClient, std::error_code> client) {
        if (!client) {
            throw std::system_error(client.error());
        }
        return std::move(*client);
    }
}
