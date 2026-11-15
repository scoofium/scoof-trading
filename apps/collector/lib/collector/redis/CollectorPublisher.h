#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "adapter/common/feed/MarketFeedStats.h"
#include "cli/Log.h"
#include "collector/MarketCollector.h"
#include "collector/redis/CollectorPublisherConfig.h"
#include "collector/redis/CollectorPublisherStats.h"
#include "connect/redis/RedisClient.h"
#include "connect/redis/message/RedisRequest.h"
#include "io/IOContext.h"
#include "io/Timer.h"

namespace scoof::collector {
    // Writes how a recording is going into Redis, for a dashboard to watch: that the collector
    // is alive, how fresh each instrument's data is, and what it has counted. It writes no
    // market data, which is the files'. Nothing here waits for Redis, nor stops the recording:
    // a request past CollectorPublisherConfig::max_pending is dropped and counted, and that and
    // a failure are told to the log, each once until requests go and succeed again.
    //
    // With `p` the prefix, every CollectorPublisherConfig::every:
    //
    // - `p:heartbeat`, a hash that expires CollectorPublisherConfig::heartbeat_ttl after it was
    //   last written: the meta, `started`, the start in milliseconds since the epoch, and the
    //   counters, a CollectorCounters as protocol/redis's encode() writes it. Gone, the collector
    //   is too, or it cannot reach Redis.
    // - `p:counters`, a stream of the counters, for charts of the rates.
    // - `p:freshness:<instrument id>:<data>`, a hash of each kind of each instrument's data
    //   recorded, a DataFreshness: its items, when the last was received, how long ago, and
    //   whether that is stale; kept when the collector is gone, to tell how fresh it was then.
    // - `p:freshness`, a set: the "<instrument id>:<data>" of those hashes.
    //
    // On the loop's thread: `context`, `client` and `collector` must outlive it, and so must
    // what `feed` reads. The client's handlers do not use the publisher, so either may go first.
    class CollectorPublisher final {
    public:
        // What the feed has counted, read each time the counters are written.
        using FeedStats = std::function<adapter::MarketFeedStats()>;
        // The time now, in milliseconds since the epoch; the system's clock unless a test's.
        using Now = std::function<std::chrono::milliseconds()>;

        CollectorPublisher(const io::IOContext& context, const redis::RedisClient& client, const MarketCollector& collector, FeedStats feed, cli::Log log,
                          CollectorPublisherConfig config = {}, Now now = {});
        ~CollectorPublisher();

        CollectorPublisher(const CollectorPublisher&) = delete;
        CollectorPublisher& operator=(const CollectorPublisher&) = delete;
        CollectorPublisher(CollectorPublisher&&) = delete;
        CollectorPublisher& operator=(CollectorPublisher&&) = delete;

        // Writes everything now, and again every config.every until destroyed.
        void start();

        // Writes everything now.
        void publish();

        [[nodiscard]]
        const CollectorPublisherStats& stats() const noexcept;

    private:
        struct Shared;

        void add_heartbeat(redis::RedisRequest& request, std::chrono::milliseconds now) const;
        void add_freshness(redis::RedisRequest& request, std::chrono::milliseconds now) const;
        void schedule();
        void send(redis::RedisRequest request);

        const io::IOContext& _context;
        const redis::RedisClient& _client;
        const MarketCollector& _collector;
        FeedStats _feed;
        CollectorPublisherConfig _config;
        Now _now;
        std::chrono::milliseconds _started;
        std::shared_ptr<Shared> _shared; // with the client's handlers, which may outlive the publisher
        std::string _heartbeat_key;
        std::string _counters_key;
        std::string _freshness_key;
        io::Timer _timer;
    };
}
