#pragma once
#include <cstddef>
#include <boost/json.hpp>

namespace core::okx {
    class SystemTime final {
    public:
        static SystemTime deserialize(const boost::json::value& json);

        friend std::ostream& operator<<(std::ostream& os, const SystemTime& t);

        std::size_t ts;
    };
}