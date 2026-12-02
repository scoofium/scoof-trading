#include "adapter/binance/protocol/Requests.h"

#include <utility>

#include "adapter/common/protocol/details/JsonWriter.h"

namespace scoof::binance {
    std::string details::stream_request(const std::string_view method, const std::span<const std::string_view> streams, const std::uint64_t id) {
        protocol::details::JsonWriter json;
        json.begin_object().member("method", method).key("params").begin_array();
        for (const std::string_view stream: streams) {
            json.string(stream);
        }
        json.end_array().key("id").number(static_cast<std::int64_t>(id)).end_object();
        return std::move(json).take();
    }
}
