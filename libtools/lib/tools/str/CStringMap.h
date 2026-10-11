#pragma once

#include <cstddef>
#include <functional>
#include <unordered_map>

#include "tools/str/CString.h"

namespace scoof {
    // A map by CString of capacity N, looked up by any std::string_view without building a key:
    // the hash and the comparison are transparent. Names, ids and topics fit inline up to the
    // capacity, so copying one from one table to another allocates nothing.
    template<typename V, std::size_t N = DYN_SIZE>
    using CStringMap = std::unordered_map<CString<N>, V, std::hash<CString<N>>, std::equal_to<>>;
}
