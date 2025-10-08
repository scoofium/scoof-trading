#include "OkxMessages.h"

namespace core::okx {
    static boost::json::array const& get_data(const boost::json::value &json) {
        assert(json.is_object());
        const auto& obj = json.as_object();
        const auto& data = obj.at("data");
        assert(data.is_array());
        return data.as_array();
    }

    SystemTime SystemTime::deserialize(const boost::json::value &json) {
        const auto& data = get_data(json);
        assert(data.size() == 1);
        assert(data[0].is_object());
        assert(data[0].as_object().contains("ts"));
        const auto& ts = data[0].as_object().at("ts");

        assert(ts.is_string());
        const auto res = std::strtol(ts.as_string().c_str(), nullptr, 10);
        return SystemTime(res);
    }

    std::ostream &operator<<(std::ostream &os, const SystemTime &t) {
        return os << "ts: " << t.ts;
    }
}
