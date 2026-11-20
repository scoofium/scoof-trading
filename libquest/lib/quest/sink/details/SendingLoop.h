#pragma once

#include <thread>

#include "connect/io/IOContext.h"

namespace scoof::quest::details {
    // An event loop and the thread that runs it, from when it is made until stop(): what an
    // IlpClient sends on, so that the loop whose data it writes never waits for it.
    //
    // Made, stopped and destroyed on one thread; context() is of any.
    class SendingLoop final {
    public:
        SendingLoop():
            _thread([this] { _context.run(); }) {}

        ~SendingLoop() {
            stop();
        }

        SendingLoop(const SendingLoop&) = delete;
        SendingLoop& operator=(const SendingLoop&) = delete;

        [[nodiscard]]
        const io::IOContext& context() const noexcept {
            return _context;
        }

        // Stops the loop and waits for its thread, so that what runs on it may be destroyed.
        void stop() {
            if (!_thread.joinable()) {
                return;
            }
            // Posted rather than called: IOContext::run() starts the loop again, so a stop made
            // before the thread reached it would be lost, and the join wait for ever. A handler
            // posted is run whenever the loop does, and stops it from inside.
            _context.post([this] { _context.stop(); });
            _thread.join();
        }

    private:
        io::IOContext _context;
        std::jthread _thread; // after the context, which it runs
    };
}
