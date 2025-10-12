#include "OkxConnector.h"

#include "utils/Crypto.h"
#include "OkxDataExtractor.h"
#include "utils/Timestamp.h"
#include <boost/log/trivial.hpp>

namespace core::okx {
    static std::string create_signature(const std::string& message, const std::string_view secret_key) {
        const auto hmac_digest = crypto::hmac_sha256(message, secret_key);
        return crypto::base64_encode(hmac_digest, SHA256_DIGEST_LENGTH);
    }

    OkxConnector::OkxConnector(HttpClient &&session, const BridgeCredentials &credentials, OkxMode mode):
        m_session(std::move(session)),
        m_credentials(credentials),
        m_mode(mode) {}

    boost::asio::awaitable<std::expected<SystemTime, OkxError>> OkxConnector::system_time() {
        const auto response = co_await m_session.get("/api/v5/public/time");
        const auto json = boost::json::parse(response.body());
        auto sys_time = SystemTimeExtractor::extract(json);
        if (!sys_time.has_value()) {
            co_return std::unexpected(sys_time.error());
        }

        co_return std::move(sys_time.value());
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::instruments(std::string_view instType) {
        const auto req = std::format("/api/v5/public/instruments?instType={}&instId=BTC-EUR", instType);
        const auto message = co_await m_session.get(req);
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::currencies(std::string_view instType) {
        const auto req = std::format("/api/v5/asset/currencies?ccy={}", instType);
        const auto message = co_await m_session.get(prepare_credentials_get(req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<std::expected<algo::Candles, OkxError>> OkxConnector::history_candles(std::string_view instId, const std::chrono::milliseconds before) {
        const auto timestamp_ms = timestamp::timestamp_ms();
        OkxCandleExtractor extractor(timestamp_ms);
        auto iter_after = timestamp_ms;
        const auto stop_timestamp = std::chrono::duration_cast<std::chrono::seconds>(before)+std::chrono::seconds(1);

        while (true) {
            const auto req = std::format("/api/v5/market/history-candles?instId={}&before={}&bar=1s&after={}", instId, before.count(), iter_after.count());
            const auto message = co_await m_session.get(prepare_credentials_get(req));
            const auto json = boost::json::parse(message.body());
            const auto latest_timestamp = extractor.extract(json);
            if (!latest_timestamp.has_value()) {
                co_return std::unexpected(latest_timestamp.error());
            }

            iter_after = latest_timestamp.value();
            if (std::chrono::duration_cast<std::chrono::seconds>(iter_after) <= stop_timestamp) {
                break;
            }
        }
/*
#ifndef NDEBUG
        const auto len_of_series = (std::chrono::duration_cast<std::chrono::seconds>(timestamp_ms)-stop_timestamp).count();
        assertion(len_of_series == extractor.size());
#endif
*/
        co_return extractor.final();
    }

    boost::asio::awaitable<std::expected<Balance, OkxError>> OkxConnector::balance(std::string_view ccy) {
        const auto req = std::format("/api/v5/asset/balances?ccy={}", ccy);
        const auto message = co_await m_session.get(prepare_credentials_get(req));
        const auto json = boost::json::parse(message.body());
        auto bal = BalanceExtractor::extract(json);
        if (!bal.has_value()) {
            co_return std::unexpected(bal.error());
        }

        co_return std::move(bal.value());
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::place_order(std::string_view instId, const OkxOrderType type, double amount, double price) {
        const auto req = "{\"instId\":\"TON-EUR\",\"tdMode\":\"cash\",\"side\":\"sell\",\"ordType\":\"limit\",\"px\":\"2004\",\"sz\":\"0.001\"}";
        const auto message = co_await m_session.post(prepare_credentials_post("/api/v5/trade/order-algo", req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::orders_history(std::string_view instType) {
        const auto req = std::format("/api/v5/trade/orders-history?instType={}", instType);
        const auto message = co_await m_session.get(prepare_credentials_get(req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<OkxConnector> OkxConnector::create_production_connection(const BridgeCredentials& credentials) {
        auto session = co_await HttpClient::create("eea.okx.com", "443");
        co_return OkxConnector(std::move(session), credentials, OkxMode::PROD);
    }

    boost::asio::awaitable<OkxConnector> OkxConnector::create_demo_connection(const BridgeCredentials& credentials) {
        auto session = co_await HttpClient::create("eea.okx.com", "443");
        co_return OkxConnector(std::move(session), credentials, OkxMode::DEMO);
    }

    HttpClient::str_request OkxConnector::prepare_credentials_get(const std::string& req) const {
        HttpClient::str_request http_req{boost::beast::http::verb::get, req, 11};
        const auto timestamp = timestamp::get_current_time_iso();
        const auto signature = create_signature(timestamp + "GET" + req, m_credentials.secret_key());
        http_req.set("OK-ACCESS-KEY", m_credentials.api_key());
        http_req.set("OK-ACCESS-SIGN", signature);
        http_req.set("OK-ACCESS-TIMESTAMP", timestamp);
        http_req.set("OK-ACCESS-PASSPHRASE", m_credentials.passphrase());
        if (m_mode == OkxMode::DEMO) {
            http_req.set("x-simulated-trading", "1");
        }

        http_req.set(boost::beast::http::field::content_type, "application/json");
        return http_req;
    }

    HttpClient::str_request OkxConnector::prepare_credentials_post(const std::string& url, const std::string& body) const {
        HttpClient::str_request http_req{boost::beast::http::verb::post, url, 11};
        const auto timestamp = timestamp::get_current_time_iso();
        const auto signature = create_signature(timestamp + "POST" + url + body, m_credentials.secret_key());
        http_req.set("OK-ACCESS-KEY", m_credentials.api_key());
        http_req.set("OK-ACCESS-SIGN", signature);
        http_req.set("OK-ACCESS-TIMESTAMP", timestamp);
        http_req.set("OK-ACCESS-PASSPHRASE", m_credentials.passphrase());
        if (m_mode == OkxMode::DEMO) {
            http_req.set("x-simulated-trading", "1");
        }

        http_req.set(boost::beast::http::field::content_type, "application/json");
        http_req.set(boost::beast::http::field::body, body);
        return http_req;
    }
}