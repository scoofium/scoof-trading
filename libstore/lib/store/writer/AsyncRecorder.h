#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "store/StoreError.h"
#include "store/writer/AsyncRecorderOptions.h"
#include "store/writer/RecordWriter.h"

namespace scoof::store {
    // Writes recordings of the item types `Ts` from a thread of its own, through their
    // RecordWriters, so that the thread receiving them, a feed's event loop, never waits for
    // Parquet: record() moves the item into a queue and returns. When the queue is full, the item
    // is dropped and counted, never waited for.
    //
    // A writer is added, before start(), for each file series: an instrument's trades, its book.
    // Items of one writer are written in the order they were recorded. The thread also closes
    // the file of a writer whose period ended AsyncRecorderOptions::linger ago, and which has had
    // no item for as long, so that an instrument gone quiet leaves no .part behind.
    //
    // What fails to be written is kept, for take_errors(), and counted: the thread knows no one
    // to tell, and its caller's thread is the one to tell anyone. A Bar refers to its BarType,
    // which must outlive the recorder's writing of it: a market feed keeps its own for good.
    //
    // close(), or destroying the recorder, writes everything recorded before, closes every file,
    // and stops the thread.
    template<typename... Ts>
    class AsyncRecorder final {
    public:
        // What record() writes `T` to, as add() gave it.
        template<typename T>
        class Sink final {
        public:
            Sink(const Sink&) noexcept = default;
            Sink& operator=(const Sink&) noexcept = default;

        private:
            friend AsyncRecorder;

            explicit Sink(const std::size_t index) noexcept:
                _index(index) {}

            std::size_t _index;
        };

        // The most errors take_errors() keeps between two calls; more are only counted.
        static constexpr std::size_t MAX_ERRORS = 64;

        explicit AsyncRecorder(AsyncRecorderOptions options = {}):
            _options(std::move(options)) {}

        ~AsyncRecorder() {
            // clang-tidy sees no cast in a class template's call of its own member: NOLINTNEXTLINE(bugprone-unused-return-value)
            static_cast<void>(close()); // no one to tell: call close() to know
        }

        AsyncRecorder(const AsyncRecorder&) = delete;
        AsyncRecorder& operator=(const AsyncRecorder&) = delete;

        // Before start(): adds `writer`, whose files the recorder now owns. Nothing once started,
        // as the thread then has the writers to itself.
        template<typename T>
        [[nodiscard]]
        std::optional<Sink<T>> add(RecordWriter<T> writer) {
            static_assert((std::is_same_v<T, Ts> || ...), "not one of the recorder's types");
            const std::lock_guard lock(_mutex);
            if (_started || _closed) {
                return std::nullopt;
            }
            _writers.emplace_back(std::in_place_type<RecordWriter<T>>, std::move(writer));
            _last_written.emplace_back();
            return Sink<T>(_writers.size() - 1);
        }

        // Starts the thread. Items recorded before wait for it; nothing if started already.
        void start() {
            const std::lock_guard lock(_mutex);
            if (!_started && !_closed) {
                _started = true;
                _thread = std::jthread([this](const std::stop_token& stop) { run(stop); });
            }
        }

        // Any thread. Queues `item` for `sink`'s writer; false, counting it as dropped, when the
        // queue is full, and once closed.
        template<typename T>
        bool record(const Sink<T> sink, T item) {
            std::unique_lock lock(_mutex);
            if (_closed || _queue.size() >= _options.capacity) {
                lock.unlock();
                _dropped.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            const bool woken = _queue.empty(); // the thread is woken only for the first item waiting
            _queue.push_back(Entry{.writer = sink._index, .item = Item(std::in_place_type<T>, std::move(item))});
            ++_queued;
            lock.unlock();
            if (woken) {
                _ready.notify_one();
            }
            return true;
        }

        // Any thread but the recorder's own, once started. Waits until every item recorded
        // before the call is written, or failed to be. For tests and orderly shutdown.
        void flush() {
            std::unique_lock lock(_mutex);
            const std::uint64_t ticket = _queued;
            _done.wait(lock, [&] { return _processed >= ticket || _stopped; });
        }

        // Writes everything recorded before, closes every writer's file, and stops the thread;
        // the first error closing a file, all of which take_errors() has too. Records nothing
        // more after. Once closed, nothing more to do.
        [[nodiscard]]
        std::expected<void, StoreError> close() {
            {
                const std::lock_guard lock(_mutex);
                if (_closed) {
                    return {};
                }
                _closed = true;
                if (!_started) {
                    // Never started: what was recorded is written all the same, by the thread.
                    _started = true;
                    _thread = std::jthread([this](const std::stop_token& stop) { run(stop); });
                }
            }
            _thread.request_stop();
            {
                // Taken between the stop and the notify, so that the thread either sees the stop
                // before it waits or is waiting already, and is woken.
                const std::lock_guard lock(_mutex);
            }
            _ready.notify_one();
            _thread.join();
            return std::move(_closing);
        }

        // Any thread. The errors since the last call, oldest first, MAX_ERRORS at most.
        [[nodiscard]]
        std::vector<StoreError> take_errors() {
            const std::lock_guard lock(_mutex);
            return std::exchange(_errors, {});
        }

        // Items dropped as the queue was full, or recorded once closed.
        [[nodiscard]]
        std::uint64_t dropped() const noexcept {
            return _dropped.load(std::memory_order_relaxed);
        }

        // Items written.
        [[nodiscard]]
        std::uint64_t written() const noexcept {
            return _written.load(std::memory_order_relaxed);
        }

        // Items, and closings of files, that failed: as many as there were errors.
        [[nodiscard]]
        std::uint64_t failed() const noexcept {
            return _failed.load(std::memory_order_relaxed);
        }

    private:
        using Writer = std::variant<RecordWriter<Ts>...>;
        using Item = std::variant<Ts...>;

        struct Entry final {
            std::size_t writer;
            Item item;
        };

        std::chrono::milliseconds now() const {
            if (_options.clock) {
                return _options.clock();
            }
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
        }

        void run(const std::stop_token& stop) {
            std::vector<Entry> batch;
            while (true) {
                bool stopping = false;
                {
                    std::unique_lock lock(_mutex);
                    _ready.wait_for(lock, _options.tick, [&] { return !_queue.empty() || stop.stop_requested(); });
                    // Taken with the queue: no item is recorded once closed, so these are the last.
                    stopping = stop.stop_requested();
                    batch.swap(_queue);
                }
                const auto at = now();
                for (Entry& entry: batch) {
                    write(entry);
                    _last_written[entry.writer] = at;
                }
                const auto count = batch.size();
                batch.clear();

                if (stopping) {
                    for (Writer& writer: _writers) {
                        if (auto closed = std::visit([](auto& file) { return file.close(); }, writer); !closed) {
                            if (_closing) {
                                _closing = std::unexpected(closed.error());
                            }
                            fail(std::move(closed.error()));
                        }
                    }
                } else {
                    const auto ended = at - _options.linger;
                    for (std::size_t i = 0; i < _writers.size(); ++i) {
                        if (_last_written[i] > ended) {
                            continue; // still being written to, though of a period past
                        }
                        if (auto closed = std::visit([&](auto& file) { return file.close_ended(ended); }, _writers[i]); !closed) {
                            fail(std::move(closed.error()));
                        }
                    }
                }

                {
                    const std::lock_guard lock(_mutex);
                    _processed += count;
                    _stopped = stopping;
                }
                _done.notify_all();
                if (stopping) {
                    return;
                }
            }
        }

        void write(Entry& entry) {
            auto written = std::visit([&]<typename T>(T& item) { return std::get<RecordWriter<T>>(_writers[entry.writer]).write(item); }, entry.item);
            if (written) {
                _written.fetch_add(1, std::memory_order_relaxed);
            } else {
                fail(std::move(written.error()));
            }
        }

        void fail(StoreError error) {
            _failed.fetch_add(1, std::memory_order_relaxed);
            const std::lock_guard lock(_mutex);
            if (_errors.size() < MAX_ERRORS) {
                _errors.push_back(std::move(error));
            }
        }

        AsyncRecorderOptions _options;
        std::vector<Writer> _writers; // the thread's alone, once started
        std::vector<std::chrono::milliseconds> _last_written; // by the clock, of each writer

        std::mutex _mutex;
        std::condition_variable _ready; // an item waits, or the stop
        std::condition_variable _done;  // items were processed
        std::vector<Entry> _queue;
        std::uint64_t _queued = 0;
        std::uint64_t _processed = 0;
        std::vector<StoreError> _errors;
        bool _started = false;
        bool _closed = false;
        bool _stopped = false; // the thread wrote its last
        std::expected<void, StoreError> _closing; // the first close() failure, the thread's until joined

        std::atomic<std::uint64_t> _dropped{0};
        std::atomic<std::uint64_t> _written{0};
        std::atomic<std::uint64_t> _failed{0};

        std::jthread _thread; // last: stopped first
    };
}
