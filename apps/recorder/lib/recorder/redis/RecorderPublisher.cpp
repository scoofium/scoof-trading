#include "recorder/redis/RecorderPublisher.h"

#include <cstddef>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

#include "connect/redis/message/RedisResult.h"
#include "protocol/redis/Absent.h"
#include "protocol/redis/Codec.h"
#include "recorder/redis/DataFreshness.h"
#include "recorder/redis/RecorderCounters.h"
#include "store/recording/RecordedData.h"

namespace scoof::recorder {
    // What the client's handlers share with the publisher. They may run after it is gone, until
    // the client is, so they hold this and do nothing once `alive` is false.
    struct RecorderPublisher::Shared final {
        RecorderLog log;
        RecorderPublisherStats stats{};
        std::size_t pending = 0;
        bool failing = false;  // told the log of a failure, and not yet of a success since
        bool dropping = false; // told the log that requests are dropped, and not yet that one went
        bool alive = true;

        void info(const std::string& line) const {
            if (log.info) {
                log.info(line);
            }
        }

        void error(const std::string& line) const {
            if (log.error) {
                log.error(line);
            }
        }

        void answered(const redis::RedisResult& result) {
            pending -= 1;
            if (!alive) {
                return;
            }
            // A command the server refused, such as one on a key of another type.
            const redis::RedisReply* refused = nullptr;
            for (std::size_t i = 0; result && i < result->size() && refused == nullptr; ++i) {
                if ((*result)[i].is_error()) {
                    refused = &(*result)[i];
                }
            }
            if (result && refused == nullptr) {
                if (failing) {
                    failing = false;
                    info("redis: publishing again");
                }
                return;
            }
            stats.failed += 1;
            if (failing) {
                return;
            }
            failing = true;
            if (!result) {
                error(std::format("redis: publishing failed: {}{}", result.error().error.message(), result.error().detail.empty() ? "" : ": " + result.error().detail));
            } else {
                // An error reply's value is the server's own words.
                error(std::format("redis: a command was refused: {}", refused->root().value));
            }
        }
    };

    namespace {
        std::chrono::milliseconds system_now() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
        }

        // Of the kinds whose streams never go quiet for long while they are up.
        bool watched(const store::RecordedData data) noexcept {
            return data == store::RecordedData::Quotes || data == store::RecordedData::Book;
        }
    }

    RecorderPublisher::RecorderPublisher(const io::IOContext& context, const redis::RedisClient& client, const MarketRecorder& recorder, FeedStats feed,
                                         RecorderLog log, RecorderPublisherConfig config, Now now):
        _context(context),
        _client(client),
        _recorder(recorder),
        _feed(std::move(feed)),
        _config(std::move(config)),
        _now(now ? std::move(now) : Now(system_now)),
        _started(_now()),
        _shared(std::make_shared<Shared>(Shared{.log = std::move(log)})),
        _heartbeat_key(_config.prefix + ":heartbeat"),
        _counters_key(_config.prefix + ":counters"),
        _freshness_key(_config.prefix + ":freshness") {}

    RecorderPublisher::~RecorderPublisher() {
        _shared->alive = false;
    }

    const RecorderPublisherStats& RecorderPublisher::stats() const noexcept {
        return _shared->stats;
    }

    void RecorderPublisher::start() {
        publish();
        schedule();
    }

    void RecorderPublisher::schedule() {
        if (_config.every.count() <= 0) {
            return;
        }
        _timer = _context.after(_config.every, [this] {
            publish();
            schedule();
        });
    }

    void RecorderPublisher::publish() {
        const auto now = _now();
        redis::RedisRequest request;
        add_heartbeat(request, now);
        add_freshness(request, now);
        send(std::move(request));
    }

    void RecorderPublisher::add_heartbeat(redis::RedisRequest& request, const std::chrono::milliseconds now) const {
        const RecorderCounters counters = RecorderCounters::of(now, _feed ? _feed() : adapter::MarketFeedStats{}, _recorder.stats());
        std::vector<std::string> fields;
        for (const auto& [name, value]: _config.meta) {
            fields.push_back(name);
            fields.push_back(value);
        }
        fields.emplace_back("started");
        fields.push_back(redis::field_text(_started));
        redis::encode(counters, fields);
        request.push_range("HSET", _heartbeat_key, fields);
        request.push("PEXPIRE", _heartbeat_key, _config.heartbeat_ttl.count());

        std::vector<std::string> entry{"MAXLEN", "~", std::to_string(_config.max_len), "*"};
        redis::encode(counters, entry);
        request.push_range("XADD", _counters_key, entry);
    }

    void RecorderPublisher::add_freshness(redis::RedisRequest& request, const std::chrono::milliseconds now) const {
        std::vector<std::string> fields;
        _recorder.each_seen([&](const std::string_view instrument, const store::RecordedData data, const DataSeen& seen) {
            const auto age = now - seen.last.value_or(_started);
            const DataFreshness fresh{
                .ts = now,
                .instrument = std::string(instrument),
                .data = store::file_kind(data),
                .items = seen.items,
                .last = seen.last,
                .age = age,
                .stale = watched(data) ? std::optional(age > _config.stale_after) : std::nullopt,
            };
            const std::string member = std::format("{}:{}", instrument, fresh.data);
            // Every field, "" for none, so that the hash keeps nothing of its writing before.
            fields.clear();
            redis::encode(fresh, fields, redis::Absent::empty);
            request.push_range("HSET", std::format("{}:{}", _freshness_key, member), fields);
            request.push("SADD", _freshness_key, member);
        });
    }

    void RecorderPublisher::send(redis::RedisRequest request) {
        Shared& shared = *_shared;
        if (shared.pending >= _config.max_pending) {
            shared.stats.dropped += 1;
            if (!shared.dropping) {
                shared.dropping = true;
                shared.error(std::format("redis: {} requests unanswered; dropping what comes until they are", shared.pending));
            }
            return;
        }
        if (shared.dropping) {
            shared.dropping = false;
            shared.info(std::format("redis: sending again, {} requests dropped so far", shared.stats.dropped));
        }
        shared.pending += 1;
        shared.stats.sent += 1;
        _client.execute(std::move(request), [shared = _shared](const redis::RedisResult& result) { shared->answered(result); });
    }
}
