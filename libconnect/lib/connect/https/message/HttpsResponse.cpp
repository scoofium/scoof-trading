#include "connect/https/message/HttpsResponse.h"

#include <algorithm>

#include <boost/beast/core/string.hpp>

namespace scoof::https {
    std::optional<std::string_view> HttpsResponse::header(const std::string_view name) const {
        const auto it = std::ranges::find_if(headers, [name](const HttpsHeader& h) { return boost::beast::iequals(h.name, name); });
        if (it == headers.end()) {
            return std::nullopt;
        }
        return it->value;
    }
}
