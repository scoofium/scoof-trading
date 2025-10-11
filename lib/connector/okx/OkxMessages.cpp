#include "OkxMessages.h"

#include "utils/Error.h"

namespace core::okx {
    static boost::json::array const& get_data(const boost::json::value &json) {
        assertion(json.is_object(), "invariant");
        const auto& obj = json.as_object();
        const auto& data = obj.at("data");
        assertion(data.is_array(), "invariant");
        return data.as_array();
    }

    SystemTime SystemTime::deserialize(const boost::json::value &json) {
        const auto& data = get_data(json);
        assertion(data.size() == 1, "invariant");
        assertion(data[0].is_object(), "invariant");
        assertion(data[0].as_object().contains("ts"), "invariant");
        const auto& ts = data[0].as_object().at("ts");

        assertion(ts.is_string(), "invariant");
        const auto res = std::strtol(ts.as_string().c_str(), nullptr, 10);
        return SystemTime(res);
    }

    Balance Balance::deserialize(const boost::json::value &json) {
        const auto& data = get_data(json);
        assertion(data[0].is_object(), "invariant");
        assertion(data[0].as_object().contains("bal"), "invariant");
        const auto& bal = data[0].as_object().at("bal");
        assertion(bal.is_string(), "invariant");
        const auto res = std::strtod(bal.as_string().c_str(), nullptr);

        assertion(data[0].as_object().contains("frozenBal"), "invariant");
        const auto& frozen = data[0].as_object().at("frozenBal");
        assertion(frozen.is_string(), "invariant");
        const auto frozen_res = std::strtod(frozen.as_string().c_str(), nullptr);

        assertion(data[0].as_object().contains("availBal"), "invariant");
        const auto& avail = data[0].as_object().at("availBal");
        assertion(avail.is_string(), "invariant");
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