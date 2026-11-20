#pragma once

#include <chrono>
#include <functional>
#include <string>

#include "adapter/common/feed/MarketFeedStats.h"
#include "collector/MarketCollector.h"
#include "collector/redis/CollectorPublisherConfig.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "connect/redis/RedisClient.h"
#include "connect/redis/message/RedisRequest.h"
#include "connect/redis/publish/RedisPublishQueue.h"
#include "connect/redis/publish/RedisPublishStats.h"
#include "output/report/Reporter.h"

namespace scoof::collector {
    // Writes how a recording is going into Redis, for a dashboard to watch: that the collector
    // is alive, how fresh each instrument's data is, and what it has counted. It writes no
    // market data, which is the files'. Nothing here waits for Redis, nor stops the recording:
    // a request past CollectorPublisherConfig::max_pending is dropped and counted, and that and
    // a failure are told to the reporter, each once until requests go and succeed again.
    //
    // With `p` the prefix, every CollectorPublisherConfig::every:
    //
    // - `p:heartbeat`, a hash that expires CollectorPublisherConfig::heartbeat_ttl after it was
    //   last written: the meta, `started`, the start in milliseconds since the epoch, and the
    //   counters, a CollectorCounters as connect/redis/codec's encode() writes it. Gone, the collector
    //   is too, or it cannot reach Redis.
    // - `p:counters`, a stream of the counters, for charts of the rates.
    // - `p:freshness:<instrument id>:<data>`, a hash of each kind of each instrument's data
    //   recorded, a DataFreshness: its items, when the last was received, how long ago, and
    //   whether that is stale; kept when the collector is gone, to tell how fresh it was then.
    // - `p:freshness`, a set: the "<instrument id>:<data>" of those hashes.
    //
    // On the loop's thread: `context`, `client`, `collector` and `reporter` must outlive it, and
    // `reporter` the client too, and so must
    // what `feed` reads. The client's handlers do not use the publisher, so either may go first.
    class CollectorPublisher final {
    public:
        // What the feed has counted, read each time the counters are written.
        using FeedStats = std::function<adapter::MarketFeedStats()>;
        // The time now, in milliseconds since the epoch; the system's clock unless a test's.
        using Now = std::function<std::chrono::milliseconds()>;

        CollectorPublisher(const io::IOContext& context, const redis::RedisClient& client, const MarketCollector& collector, FeedStats feed, output::Reporter& reporter,
                          CollectorPublisherConfig config = {}, Now now = {});
        CollectorPublisher(const CollectorPublisher&) = delete;
        CollectorPublisher& operator=(const CollectorPublisher&) = delete;
        CollectorPublisher(CollectorPublisher&&) = delete;
        CollectorPublisher& operator=(CollectorPublisher&&) = delete;

        // Writes everything now, and again every config.every until destroyed.
        void start();

        // Writes everything now.
        void publish();

        [[nodiscard]]
        const redis::RedisPublishStats& stats() const noexcept;

    private:
        void add_heartbeat(redis::RedisRequest& request, std::chrono::milliseconds now) const;
        void add_freshness(redis::RedisRequest& request, std::chrono::milliseconds now) const;
        void schedule();

        const io::IOContext& _context;
        const MarketCollector& _collector;
        FeedStats _feed;
        CollectorPublisherConfig _config;
        Now _now;
        std::chrono::milliseconds _started;
        redis::RedisPublishQueue _queue;
        std::string _heartbeat_key;
        std::string _counters_key;
        std::string _freshness_key;
        io::Timer _timer;
    };
}
