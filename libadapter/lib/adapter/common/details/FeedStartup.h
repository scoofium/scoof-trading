#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <utility>

#include "adapter/common/instrument/InstrumentLoadSummary.h"
#include "adapter/common/stream/Backoff.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"

namespace scoof::adapter::details {
    // When a market feed's streams may connect: once its instrument lists are loaded, as the
    // data is converted at each instrument's precision, and while it is started. start() loads
    // the lists, trying again after a delay until a load succeeds; they are loaded once, for
    // every later start(). `LoadError` is the venue's InstrumentLoadError.
    //
    // Use it on the loop's thread, or while no thread runs the loop.
    template<typename LoadError>
    class FeedStartup final {
    public:
        using Done = std::move_only_function<void(std::expected<InstrumentLoadSummary, LoadError>)>;

        struct Hooks final {
            // Starts a load of the instrument lists, which calls `done` once.
            std::function<void(Done done)> load{};
            // A load failed while started; it is tried again after a delay.
            std::function<void(const LoadError&)> on_error{};
            // The lists are loaded, started or not.
            std::function<void()> on_ready{};
            // The streams may connect: ready, and started.
            std::function<void()> connect{};
        };

        FeedStartup(const io::IOContext& context, const BackoffOptions retry, const std::uint64_t seed, Hooks hooks):
            _context(context),
            _hooks(std::move(hooks)),
            _backoff(retry, seed) {}

        void start() {
            if (_started) {
                return;
            }
            _started = true;
            if (_ready) {
                _hooks.connect();
                return;
            }
            _backoff.reset();
            load();
        }

        // Stops retrying; a load in progress still makes the feed ready.
        void stop() {
            _started = false;
            _retry.cancel();
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _ready;
        }

        // Ready and started: a stream made now connects at once.
        [[nodiscard]]
        bool live() const noexcept {
            return _started && _ready;
        }

    private:
        void load() {
            if (_loading) {
                return;
            }
            _loading = true;
            _hooks.load([this](const std::expected<InstrumentLoadSummary, LoadError>& outcome) {
                _loading = false;
                if (!outcome) {
                    if (!_started) {
                        return; // tried again on the next start()
                    }
                    if (_hooks.on_error) {
                        _hooks.on_error(outcome.error());
                    }
                    _retry = _context.after(_backoff.next(), [this] { load(); });
                    return;
                }
                // Ready even when stopped meanwhile: the registries have the instruments, so the
                // next start() need not load them again, and history requests need not wait for it.
                _ready = true;
                if (_hooks.on_ready) {
                    _hooks.on_ready();
                }
                if (_started) {
                    _hooks.connect();
                }
            });
        }

        const io::IOContext& _context;
        Hooks _hooks;
        Backoff _backoff;
        io::Timer _retry;
        bool _started = false;
        bool _ready = false;
        bool _loading = false;
    };
}
