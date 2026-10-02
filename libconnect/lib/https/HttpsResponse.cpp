#include "HttpsResponse.h"

#include <algorithm>
#include <cctype>

namespace scoof::https {
    namespace {
        bool equals_ignoring_case(const std::string_view a, const std::string_view b) {
            return std::ranges::equal(a, b, [](const unsigned char x, const unsigned char y) {
                return std::tolower(x) == std::tolower(y);
            });
        }
    }

    std::optional<std::string_view> HttpsResponse::header(const std::string_view name) const {
        const auto it = std::ranges::find_if(headers, [name](const HttpsHeader& h) { return equals_ignoring_case(h.name, name); });
        if (it == headers.end()) {
            return std::nullopt;
        }
        return it->value;
    }
}
