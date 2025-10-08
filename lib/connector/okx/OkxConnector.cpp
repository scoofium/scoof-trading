#include "OkxConnector.h"

#include "utils/Crypto.h"
#include "OkxCandlesExtractor.h"
#include "utils/Timestamp.h"

namespace core::okx {
    static std::string create_signature(const std::string& message, const std::string& secret_key) {
        const auto hmac_digest = crypto::hmac_sha256(message, secret_key);
        return crypto::base64_encode(hmac_digest, SHA256_DIGEST_LENGTH);
    }

    boost::asio::awaitable<SystemTime> OkxConnector::system_time() const {
        const auto response = co_await m_session.get("/api/v5/public/time");
        const auto json = boost::json::parse(response.body());
        co_return SystemTime::deserialize(json);
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::instruments(std::string_view instType) const {
        const auto req = std::format("/api/v5/public/instruments?instType={}&instId=BTC-EUR", instType);
        const auto message = co_await m_session.get(req);
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::currencies(std::string_view instType) const {
        const auto req = std::format("/api/v5/asset/currencies?ccy={}", instType);
        const auto message = co_await m_session.get(prepare_credentials(req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<algo::Candles> OkxConnector::history_candles(std::string_view instId) const {
        const auto req = std::format("/api/v5/market/history-candles?instId={}", std::move(instId));
        const auto message = co_await m_session.get(prepare_credentials(req));
        co_return OkxCandlesExtractor::extract(message.body());
    }

    HttpClient::str_request OkxConnector::prepare_credentials(const std::string& req) const {
        HttpClient::str_request http_req{boost::beast::http::verb::get, req, 11};
        const auto timestamp = timestamp::get_current_time_iso();
        const auto signature = create_signature(timestamp + "GET" + req, m_secret_key);
        http_req.set("OK-ACCESS-KEY", m_api_key);
        http_req.set("OK-ACCESS-SIGN", signature);
        http_req.set("OK-ACCESS-TIMESTAMP", timestamp);
        http_req.set("OK-ACCESS-PASSPHRASE", m_passphrase);
        http_req.set(boost::beast::http::field::content_type, "application/json");
        return http_req;
    }
}
