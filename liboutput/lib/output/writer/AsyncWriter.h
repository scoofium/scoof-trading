#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "output/sink/Sink.h"
#include "output/writer/AsyncWriterOptions.h"

namespace scoof::output {
    namespace details {
        class SpscRing;
    }

    // Writes records, text or binary, to a Sink from a thread of its own, so that the threads producing them
    // never wait for the sink: write() copies a record into the calling thread's ring buffer and
    // returns. When a thread's ring is full, the record is dropped and counted, never waited for.
    //
    // Records of one thread are written in the order it wrote them; those of different threads
    // in no particular order. A thread's ring is made on its first write(), which allocates: call
    // prepare() first on a thread where that must not happen.
    //
    // Destroying the writer writes everything written before, flushes the sink, and stops its thread.
    class AsyncWriter final {
    public:
        explicit AsyncWriter(std::unique_ptr<Sink> sink, AsyncWriterOptions options = {});
        ~AsyncWriter();

        AsyncWriter(const AsyncWriter&) = delete;
        AsyncWriter& operator=(const AsyncWriter&) = delete;

        // Any thread. Copies `record` to be written; false, counting it as dropped, when the
        // thread's ring has no room, or it is longer than max_record().
        bool write(std::string_view record);

        // The same for a record of several `parts`, copied in one after another, without first
        // being joined.
        bool write(std::span<const std::string_view> parts);

        // Any thread: makes the calling thread's ring, so that its first write() does not.
        void prepare();

        // Any thread but the writer's own. Waits until everything written before the call is
        // written and the sink flushed. For tests and orderly shutdown, not a hot path.
        void flush();

        [[nodiscard]]
        std::size_t max_record() const noexcept;

        // Records dropped as their thread's ring was full, or as too long.
        [[nodiscard]]
        std::uint64_t dropped() const noexcept {
            return _dropped.load(std::memory_order_relaxed);
        }

        // Records handed to the sink.
        [[nodiscard]]
        std::uint64_t written() const noexcept {
            return _written.load(std::memory_order_relaxed);
        }

    private:
        details::SpscRing& ring();
        void run(const std::stop_token& stop);
        std::size_t drain();

        const std::uint64_t _id; // tells this writer from others a thread's cache has met
        AsyncWriterOptions _options;
        std::unique_ptr<Sink> _sink;

        std::mutex _rings_mutex;
        std::vector<std::unique_ptr<details::SpscRing>> _rings; // one per producing thread

        std::atomic<std::uint64_t> _dropped{0};
        std::atomic<std::uint64_t> _written{0};

        // flush(): requests counted, and the last one completed.
        std::mutex _flush_mutex;
        std::condition_variable _flushed_cv;
        std::uint64_t _flush_requested{0};
        std::uint64_t _flush_done{0};
        std::atomic<bool> _flush_pending{false};

        std::string _batch; // the writer thread's
        std::jthread _thread; // last: started when the rest is ready, stopped first
    };
}
