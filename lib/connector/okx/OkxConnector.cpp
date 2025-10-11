#include "OkxConnector.h"

#include "utils/Crypto.h"
#include "OkxCandlesExtractor.h"
#include "utils/Timestamp.h"

namespace core::okx {
    static std::string create_signature(const std::string& message, const std::string_view secret_key) {
        const auto hmac_digest = crypto::hmac_sha256(message, secret_key);
        return crypto::base64_encode(hmac_digest, SHA256_DIGEST_LENGTH);
    }

    OkxConnector::OkxConnector(HttpClient &&session, const BridgeCredentials &credentials):
        m_session(std::move(session)),
        m_credentials(credentials) {}

    boost::asio::awaitable<SystemTime> OkxConnector::system_time() {
        const auto response = co_await m_session.get("/api/v5/public/time");
        const auto json = boost::json::parse(response.body());
        co_return SystemTime::deserialize(json);
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::instruments(std::string_view instType) {
        const auto req = std::format("/api/v5/public/instruments?instType={}&instId=BTC-EUR", instType);
        const auto message = co_await m_session.get(req);
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::currencies(std::string_view instType) {
        const auto req = std::format("/api/v5/asset/currencies?ccy={}", instType);
        const auto message = co_await m_session.get(prepare_credentials(req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<algo::Candles> OkxConnector::history_candles(std::string_view instId, const std::chrono::milliseconds before) {
        OkxCandlesExtractor extractor;
        const auto timestamp_ms = timestamp::timestamp_ms();
        auto iter_after = timestamp_ms;
        const auto stop_timestamp = std::chrono::duration_cast<std::chrono::seconds>(before)+std::chrono::seconds(1);

        while (true) {
            const auto req = std::format("/api/v5/market/history-candles?instId={}&before={}&bar=1s&after={}", instId, before.count(), iter_after.count());
            const auto message = co_await m_session.get(prepare_credentials(req));
            extractor.extract(message.body());
            const auto latest_timestamp = extractor.latest_timestamp();
            if (!latest_timestamp.has_value()) {
                break;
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

    boost::asio::awaitable<Balance> OkxConnector::balance(std::string_view ccy) {
        const auto req = std::format("/api/v5/asset/balances?ccy={}", ccy);
        const auto message = co_await m_session.get(prepare_credentials(req));
        const auto json = boost::json::parse(message.body());
        co_return Balance::deserialize(json);
    }

    boost::asio::awaitable<OkxConnector> OkxConnector::create(const BridgeCredentials& credentials) {
        auto session = co_await HttpClient::create("eea.okx.com", "443");
        co_return OkxConnector(std::move(session), credentials);
    }

    HttpClient::str_request OkxConnector::prepare_credentials(const std::string& req) const {
        HttpClient::str_request http_req{boost::beast::http::verb::get, req, 11};
        const auto timestamp = timestamp::get_current_time_iso();
        const auto signature = create_signature(timestamp + "GET" + req, m_credentials.secret_key());
        http_req.set("OK-ACCESS-KEY", m_credentials.api_key());
        http_req.set("OK-ACCESS-SIGN", signature);
        http_req.set("OK-ACCESS-TIMESTAMP", timestamp);
        http_req.set("OK-ACCESS-PASSPHRASE", m_credentials.passphrase());
        http_req.set(boost::beast::http::field::content_type, "application/json");
        return http_req;
    }
}