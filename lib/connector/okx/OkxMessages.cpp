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

    Balance Balance::deserialize(const boost::json::value &json) {
        const auto& data = get_data(json);
        assert(data[0].is_object());
        assert(data[0].as_object().contains("bal"));
        const auto& bal = data[0].as_object().at("bal");
        assert(bal.is_string());
        const auto res = std::strtod(bal.as_string().c_str(), nullptr);

        assert(data[0].as_object().contains("frozenBal"));
        const auto& frozen = data[0].as_object().at("frozenBal");
        assert(frozen.is_string());
        const auto frozen_res = std::strtod(frozen.as_string().c_str(), nullptr);

        assert(data[0].as_object().contains("availBal"));
        const auto& avail = data[0].as_object().at("availBal");
        assert(avail.is_string());
        const auto avail_res = std::strtod(avail.as_string().c_str(), nullptr);

        return Balance(res, frozen_res, avail_res);
    }

    std::ostream &operator<<(std::ostream &os, const SystemTime &t) {
        return os << "ts: " << t.ts;
    }

    std::ostream & operator<<(std::ostream &os, const Balance &t) {
        return os << "bal: " << t.balance << " frozen: " << t.frozen_balance << " avail: " << t.available_balance;
    }
}
