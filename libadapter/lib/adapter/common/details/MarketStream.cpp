#include "adapter/common/details/MarketStream.h"

#include <chrono>
#include <utility>

namespace scoof::adapter::details {
    MarketStream::MarketStream(const io::IOContext& context, const std::string_view name, ws::WSEndpoint endpoint, StreamProtocol protocol,
                               StreamOptions options, const MarketStreamOwner owner, Hooks hooks):
        outage(name),
        connection(context, std::move(endpoint), std::move(protocol), {
            .on_connected = [this, owner, on_connected = std::move(hooks.on_connected)] {
                if (on_connected) {
                    on_connected();
                }
                outage.connected(now(owner.clock).since_epoch(), owner.on_reconnected);
            },
            .on_message = std::move(hooks.on_message),
            .on_disconnected = [this, owner](const ws::WSCloseInfo&, std::chrono::milliseconds) {
                ++owner.stats.disconnects;
                outage.disconnected(now(owner.clock).since_epoch(), connection, owner.bars, owner.on_disconnected);
            },
            .on_refused = [owner](const std::string_view topic) {
                ++owner.stats.refused_topics;
                if (owner.on_refused) {
                    owner.on_refused(topic);
                }
            },
        }, std::move(options)) {}
}
