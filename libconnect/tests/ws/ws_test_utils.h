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

#include "connect/io/IOContext.h"
#include "connect/ws/WSClient.h"

namespace scoof::ws::test {
    constexpr auto DEADLINE = std::chrono::seconds(30);

    // What the callbacks saw. The connection ending stops `context`, so that a test can run it
    // until then.
    struct Recorder final {
        explicit Recorder(const io::IOContext& context) noexcept:
            context(&context) {}

        const io::IOContext* context;
        int opens{};
        int closes{};
        std::error_code close_error; // close_info.error, for brevity
        WSCloseInfo close_info;
        std::vector<std::string> messages;

        // Callbacks that only record; `on_message` also runs `react` after recording.
        WSCallbacks callbacks(std::function<void(WSConnection, std::string_view)> react = {}) {
            return {
                .on_open = [this](WSConnection) { ++opens; },
                .on_message = [this, react = std::move(react)](const WSConnection connection, const std::string_view message) {
                    messages.emplace_back(message);
                    if (react) {
                        react(connection, message);
                    }
                },
                .on_close = [this](const WSCloseInfo& info) {
                    ++closes;
                    close_error = info.error;
                    close_info = info;
                    context->stop();
                },
            };
        }
    };

    // Runs the loop until it is stopped, as a Recorder does when the connection ends, or for at
    // most `deadline`.
    inline void run_with_deadline(const io::IOContext& context, const std::chrono::milliseconds deadline = DEADLINE) {
        std::jthread watchdog([&context, deadline](const std::stop_token& stop) {
            std::mutex mutex;
            std::condition_variable_any cv;
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, stop, deadline, [&stop] { return stop.stop_requested(); })) {
                context.stop();
            }
        });
        context.run();
    }

    inline WSClient connect_or_throw(std::expected<WSClient, std::error_code> client) {
        if (!client) {
            throw std::system_error(client.error());
        }
        return std::move(*client);
    }
}
