#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>

#include "connect/https/HttpsClient.h"
#include "connect/https/message/HttpsHeader.h"
#include "connect/https/message/HttpsResult.h"
#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpOptions.h"
#include "connect/ilp/IlpStats.h"
#include "connect/ilp/error/IlpFailure.h"
#include "connect/io/details/ContextImpl.h"

namespace scoof::ilp::detail {
    // The queue of what waits to be sent, and the batch on its way, over an HTTPS client of
    // its own. The handlers of its requests and of its timer hold a weak reference to it, as it
    // owns both the HTTPS client and the timer, so that once the IlpClient is gone, what comes
    // back is let be. The work another thread posts to the loop holds a strong one, so that the
    // sender is there when it runs, and does nothing once abandoned; the loop's queue, not the
    // sender, holds it, so it is let go of once run, or with the context.
    //
    // send(), flush(), close() and stats() are of any thread; the rest, of the loop's.
    class Sender final: public std::enable_shared_from_this<Sender> {
    public:
        Sender(io::detail::ContextImpl& context, https::HttpsClient http, IlpOptions options);

        Sender(const Sender&) = delete;
        Sender& operator=(const Sender&) = delete;

        [[nodiscard]]
        io::detail::ContextImpl& context() noexcept {
            return _context;
        }

        [[nodiscard]]
        std::expected<void, std::error_code> send(IlpBuffer buffer);
        void flush(std::move_only_function<void()> done);
        void close();

        [[nodiscard]]
        IlpStats stats() const noexcept;

        // Stops everything without calling back: the IlpClient is being destroyed.
        void abandon();

    private:
        using Clock = std::chrono::steady_clock;

        // A buffer's lines, waiting to go; `seq` counts them, so that a flush knows when what
        // was sent before it is done.
        struct Waiting final {
            std::string bytes;
            std::size_t rows;
            std::uint64_t seq;
        };

        // The batch on its way: buffers sent together, until the server took them or they
        // were given up on.
        struct Batch final {
            std::string body{};
            std::size_t rows{0};
            std::uint64_t last_seq{0};
            Clock::time_point first_try{};
            std::chrono::milliseconds backoff{};
            bool written{false}; // sent once at least: from then on, sent again as it is
        };

        enum class Settings: std::uint8_t {
            unknown,  // not asked for yet, or asking failed
            fetching, // asked for
            known,    // `_version_taken` says whether the server takes the client's version
        };

        // Run on the loop's thread, whatever thread asked.
        void on_loop(std::move_only_function<void(Sender&)> work);

        void enqueue(std::string bytes, std::size_t rows);

        // Takes a batch off the queue, if none is on its way, and sends it.
        void next();
        // Adds to the batch what waits and fits, until it is first written.
        void top_up();
        // Sends the batch, asking for the server's settings first when they are not known.
        void attempt();
        void on_settings(https::HttpsResult result);
        void on_written(https::HttpsResult result);

        // Tries the batch again after its backoff, if it may be and there is time, else loses it.
        void retry_or_fail(IlpFailure failure, bool retriable);
        void fail(IlpFailure failure);
        void succeed();
        // The batch is done with: what waited for it is told, and the next goes.
        void complete();

        void drop_everything();

        [[nodiscard]]
        std::vector<https::HttpsHeader> headers() const;

        io::detail::ContextImpl& _context;
        boost::asio::io_context& _io;
        std::optional<https::HttpsClient> _http; // reset when abandoned, so that nothing calls back
        IlpOptions _options;
        std::string _authorization;

        std::deque<Waiting> _queue;
        std::optional<Batch> _batch;
        boost::asio::steady_timer _retry_timer;
        bool _retry_waiting{false};
        Settings _settings{Settings::unknown};
        bool _version_taken{false};

        std::uint64_t _enqueued_seq{0};
        std::uint64_t _done_seq{0};
        std::deque<std::pair<std::uint64_t, std::move_only_function<void()>>> _flushes;

        bool _abandoned{false};
        bool _closing_http{false}; // inside _http->close(), which must not be destroyed under it

        // Of any thread.
        std::atomic<bool> _closed{false};
        std::atomic<std::size_t> _pending_bytes{0};
        std::atomic<std::size_t> _rows_sent{0};
        std::atomic<std::size_t> _bytes_sent{0};
        std::atomic<std::size_t> _requests_sent{0};
        std::atomic<std::size_t> _rows_dropped{0};
        std::atomic<std::size_t> _rows_failed{0};
        std::atomic<std::size_t> _retries{0};
    };
}
