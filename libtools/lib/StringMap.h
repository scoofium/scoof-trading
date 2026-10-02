#pragma once

#include <functional>
#include <string>
#include <unordered_map>

#include "str/details/StringHash.h"

namespace scoof {
    /// Lets string-keyed maps be probed with a string_view, without building a std::string. The
    /// same hash as CString's: hash_bytes, about twice as fast as std::hash on short keys.
    using StringHash = details::StringHash;

    template<typename V>
    using StringMap = std::unordered_map<std::string, V, StringHash, std::equal_to<>>;
}
