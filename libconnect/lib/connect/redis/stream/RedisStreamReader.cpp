#include "connect/redis/stream/RedisStreamReader.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "connect/io/Timer.h"
#include "connect/redis/RedisClient.h"
#include "connect/redis/message/RedisRequest.h"
#include "connect/redis/stream/RedisStreams.h"

namespace scoof::redis {
    struct RedisStreamReader::State final {
        enum class Phase: std::uint8_t {
            resolve, // learning the ID of the newest entry, to start after it
            history, // reading what the stream held, a page at a time
            live,    // waiting for entries as they are added
        };

        State(const io::IOContext& context, RedisClient client, std::string key, RedisStreamReaderOptions options, RedisStreamCallbacks callbacks):
            context(context),
            client(std::move(client)),
            key(std::move(key)),
            options(std::move(options)),
            callbacks(std::move(callbacks)),
            last(this->options.after),
            phase(last == "$" ? Phase::resolve : Phase::history) {}

        // Sends the read the phase is at.
        void read() {
            client.execute(request(), [this](RedisResult result) { on_result(std::move(result)); });
        }

        [[nodiscard]]
        RedisRequest request() const {
            switch (phase) {
                case Phase::resolve:
                    return RedisRequest("XREVRANGE", key, "+", "-", "COUNT", 1);
                case Phase::history:
                    // "(" makes the start exclusive (Redis 6.2), so that the last entry handed on
                    // is not read again.
                    return RedisRequest("XRANGE", key, last == "0" ? std::string("-") : "(" + last, "+", "COUNT", options.count);
                case Phase::live:
                    break;
            }
            return RedisRequest("XREAD", "COUNT", options.count, "BLOCK", options.block.count(), "STREAMS", key, last);
        }

        void on_result(RedisResult result) {
            if (!result) {
                return fail(result.error());
            }
            const auto& reply = (*result)[0];
            auto entries = phase == Phase::live ? read_entries(reply, key) : range_entries(reply);
            if (!entries) {
                return fail(entries.error());
            }

            switch (phase) {
                case Phase::resolve:
                    // Started at "$": after the newest entry, or the stream's very start when
                    // it has none, so that nothing added from now on is missed.
                    last = entries->empty() ? std::string("0-0") : std::string(entries->front().id());
                    phase = Phase::live;
                    if (!call(callbacks.on_live)) {
                        return;
                    }
                    break;
                case Phase::history: {
                    const bool caught_up = entries->size() < options.count;
                    if (!hand_on(*entries)) {
                        return;
                    }
                    if (caught_up) {
                        phase = Phase::live;
                        if (!call(callbacks.on_live)) {
                            return;
                        }
                    }
                    break;
                }
                case Phase::live:
                    if (!hand_on(*entries)) {
                        return;
                    }
                    break;
            }
            read();
        }

        // Hands `entries` on; false when the reader was destroyed meanwhile.
        bool hand_on(const std::vector<RedisStreamEntry>& entries) {
            if (entries.empty()) {
                return true;
            }
            last = std::string(entries.back().id());
            return call(callbacks.on_entries, entries);
        }

        void fail(const RedisFailure& failure) {
            if (!call(callbacks.on_error, failure)) {
                return;
            }
            retry = context.after(options.retry_wait, [this] { read(); });
        }

        // Calls `callback` if set; false when it destroyed the reader, and with it this.
        template<typename Callback, typename... Args>
        bool call(const Callback& callback, const Args&... args) {
            if (!callback) {
                return true;
            }
            const std::weak_ptr<const void> alive_now = alive;
            callback(args...);
            return !alive_now.expired();
        }

        const io::IOContext& context;
        RedisClient client;
        std::string key;
        RedisStreamReaderOptions options;
        RedisStreamCallbacks callbacks;
        std::string last; // the ID of the last entry handed on, or the one to start after
        Phase phase;
        io::Timer retry;
        // Gone with the state, so that a callback that destroyed the reader is told apart.
        std::shared_ptr<const void> alive = std::make_shared<int>(0);
    };

    RedisStreamReader::RedisStreamReader(std::unique_ptr<State> state) noexcept:
        _state(std::move(state)) {}

    RedisStreamReader::~RedisStreamReader() = default;
    RedisStreamReader::RedisStreamReader(RedisStreamReader&&) noexcept = default;
    RedisStreamReader& RedisStreamReader::operator=(RedisStreamReader&&) noexcept = default;

    std::expected<RedisStreamReader, std::error_code> RedisStreamReader::create(const io::IOContext& context, RedisEndpoint endpoint, RedisOptions options, std::string key, RedisStreamReaderOptions reader, RedisStreamCallbacks callbacks) {
        options.request_timeout += reader.block;
        if (options.health_check_interval.count() > 0) {
            // A connection that reads nothing for twice the interval is taken for dead.
            options.health_check_interval = std::max(options.health_check_interval, reader.block);
        }
        auto client = RedisClient::create(context, std::move(endpoint), std::move(options));
        if (!client) {
            return std::unexpected(client.error());
        }
        auto state = std::make_unique<State>(context, std::move(*client), std::move(key), std::move(reader), std::move(callbacks));
        state->read();
        return RedisStreamReader(std::move(state));
    }

    std::string_view RedisStreamReader::last_id() const noexcept {
        return _state->last;
    }
}
