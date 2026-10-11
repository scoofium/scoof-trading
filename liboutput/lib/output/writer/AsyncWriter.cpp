#include "output/writer/AsyncWriter.h"

#include <algorithm>
#include <utility>

#include "output/details/SpscRing.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace scoof::output {
    using details::SpscRing;

    namespace {
        std::atomic<std::uint64_t> next_writer_id{1};

        // The rings this thread writes to, by writer id. Ids are never reused, so an entry left by
        // a destroyed writer is never mistaken for a later one's.
        struct ThreadRing final {
            std::uint64_t writer;
            SpscRing* ring;
        };
        thread_local std::vector<ThreadRing> thread_rings;

        // How the writer's thread sleeps while idle. On Windows sleep_for rounds up to the timer's
        // ~15.6 ms tick, a ring's worth of records for a busy producer, so it waits on a
        // high-resolution timer instead, where the system has one (Windows 10 1803 and later).
        class IdleSleep final {
        public:
#ifdef _WIN32
            IdleSleep() noexcept:
                _timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}

            ~IdleSleep() {
                if (_timer != nullptr) {
                    CloseHandle(_timer);
                }
            }

            void operator()(const std::chrono::microseconds duration) const {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>(duration.count()) * 10; // relative, in 100 ns units
                if (_timer == nullptr || !SetWaitableTimer(_timer, &due, 0, nullptr, nullptr, FALSE)) {
                    std::this_thread::sleep_for(duration);
                    return;
                }
                WaitForSingleObject(_timer, INFINITE);
            }

            IdleSleep(const IdleSleep&) = delete;
            IdleSleep& operator=(const IdleSleep&) = delete;

        private:
            HANDLE _timer;
#else
            void operator()(const std::chrono::microseconds duration) const {
                std::this_thread::sleep_for(duration);
            }
#endif
        };
    }

    AsyncWriter::AsyncWriter(std::unique_ptr<Sink> sink, const AsyncWriterOptions options):
        _id(next_writer_id.fetch_add(1, std::memory_order_relaxed)),
        _options(options),
        _sink(std::move(sink)),
        _thread([this](const std::stop_token& stop) { run(stop); }) {}

    AsyncWriter::~AsyncWriter() {
        _thread.request_stop();
        _thread.join(); // the thread writes what is left before it ends
        // Only this thread's cache can be cleaned here. Other threads keep an entry for this
        // writer, which no later writer matches, as ids are not reused; it is never followed.
        std::erase_if(thread_rings, [this](const ThreadRing& entry) { return entry.writer == _id; });
    }

    std::size_t AsyncWriter::max_record() const noexcept {
        return SpscRing::max_record_for(_options.ring_capacity);
    }

    SpscRing& AsyncWriter::ring() {
        for (const ThreadRing& entry: thread_rings) {
            if (entry.writer == _id) {
                return *entry.ring;
            }
        }
        SpscRing* made = nullptr;
        {
            const std::lock_guard lock(_rings_mutex);
            made = _rings.emplace_back(std::make_unique<SpscRing>(_options.ring_capacity)).get();
        }
        thread_rings.push_back({_id, made});
        return *made;
    }

    void AsyncWriter::prepare() {
        static_cast<void>(ring());
    }

    bool AsyncWriter::write(const std::string_view record) {
        return write(std::span<const std::string_view>(&record, 1));
    }

    bool AsyncWriter::write(const std::span<const std::string_view> parts) {
        if (ring().push(parts)) {
            return true;
        }
        _dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    void AsyncWriter::flush() {
        std::unique_lock lock(_flush_mutex);
        const std::uint64_t ticket = ++_flush_requested;
        _flush_pending.store(true, std::memory_order_release);
        _flushed_cv.wait(lock, [&] { return _flush_done >= ticket; });
    }

    std::size_t AsyncWriter::drain() {
        // The rings made so far; one made meanwhile waits for the next pass.
        std::vector<SpscRing*> rings;
        {
            const std::lock_guard lock(_rings_mutex);
            rings.reserve(_rings.size());
            for (const auto& ring: _rings) {
                rings.push_back(ring.get());
            }
        }
        _batch.clear();
        std::size_t count = 0;
        for (SpscRing* ring: rings) {
            count += ring->drain([this](const std::string_view record) { _batch.append(record); });
        }
        if (!_batch.empty()) {
            _sink->write(_batch);
            _written.fetch_add(count, std::memory_order_relaxed);
        }
        return count;
    }

    void AsyncWriter::run(const std::stop_token& stop) {
        const IdleSleep idle_sleep;
        auto last_flush = std::chrono::steady_clock::now();
        bool unflushed = false;
        while (true) {
            // Taken before draining, so that what it asks for is drained in this pass.
            const bool flush_requested = _flush_pending.exchange(false, std::memory_order_acq_rel);
            std::uint64_t requested = 0;
            if (flush_requested) {
                const std::lock_guard lock(_flush_mutex);
                requested = _flush_requested;
            }
            const bool stopping = stop.stop_requested();

            const std::size_t count = drain();
            unflushed = unflushed || count != 0;
            const auto now = std::chrono::steady_clock::now();
            const bool idle = count == 0;
            if (unflushed && (flush_requested || stopping || idle || now - last_flush >= _options.flush_interval)) {
                _sink->flush();
                unflushed = false;
                last_flush = now;
            }
            if (flush_requested) {
                {
                    const std::lock_guard lock(_flush_mutex);
                    _flush_done = std::max(_flush_done, requested);
                }
                _flushed_cv.notify_all();
            }
            if (stopping) {
                return; // everything written before the stop was drained in this pass
            }
            if (idle) {
                idle_sleep(_options.idle_sleep);
            }
        }
    }
}
