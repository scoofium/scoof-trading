#pragma once

#include <array>
#include <cstddef>
#include <memory>

namespace scoof::adapter::details {
    // A market feed's streams, by slot: one per category, or per kind of stream, each made when
    // first subscribed to. `Stream` holds its StreamConnection as `connection`.
    template<typename Stream, std::size_t N>
    class FeedStreams final {
    public:
        // The stream in `slot`; null if it was never made, so has nothing to unsubscribe from.
        [[nodiscard]]
        Stream* find(const std::size_t slot) const noexcept {
            return _slots[slot].get();
        }

        // The stream in `slot`, made by `make()` if it is not yet; started at once if `connect`.
        template<typename Make>
        Stream& get(const std::size_t slot, const bool connect, Make&& make) {
            auto& stream = _slots[slot];
            if (!stream) {
                stream = make();
                if (connect) {
                    stream->connection.start();
                }
            }
            return *stream;
        }

        void start() {
            for (const auto& stream: _slots) {
                if (stream) {
                    stream->connection.start();
                }
            }
        }

        void stop() {
            for (const auto& stream: _slots) {
                if (stream) {
                    stream->connection.stop();
                }
            }
        }

        // Destroys the streams, with their subscriptions.
        void clear() noexcept {
            for (auto& stream: _slots) {
                stream.reset();
            }
        }

    private:
        std::array<std::unique_ptr<Stream>, N> _slots;
    };
}
