#include "OkxConnector.h"

#include <boost/asio/deadline_timer.hpp>

#include "utils/Crypto.h"
#include "OkxDataExtractor.h"
#include "utils/Timestamp.h"
#include <boost/log/trivial.hpp>

#include "utils/Error.h"


namespace core::okx {
    static std::string create_signature(const std::string& message, const std::string_view secret_key) {
        const auto hmac_digest = crypto::hmac_sha256(message, secret_key);
        return crypto::base64_encode(hmac_digest, SHA256_DIGEST_LENGTH);
    }

    OkxConnector::OkxConnector(HttpClient &&session, const Credentials &credentials, boost::asio::io_context& ioc, algo::TradingMode mode):
        m_session(std::move(session)),
        m_credentials(credentials),
        m_ioc(ioc),
        m_mode(mode) {}

    boost::asio::awaitable<std::expected<algo::SystemTime, OkxError>> OkxConnector::system_time() {
        const auto response = co_await m_session.get("/api/v5/public/time");
        const auto json = boost::json::parse(response.body());
        co_return extractor::SystemTimeExtractor::extract(json);
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::instruments(std::string_view instType) {
        const auto req = std::format("/api/v5/public/instruments?instType={}", instType);
        const auto message = co_await m_session.get(req);
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::currencies(std::string_view instType) {
        const auto req = std::format("/api/v5/asset/currencies?ccy={}", instType);
        const auto message = co_await m_session.get(prepare_get_request(req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<std::expected<algo::Candles, OkxError>> OkxConnector::history_candles(const algo::Instrument instId, algo::TimeBar bar, const std::chrono::milliseconds now, const std::chrono::milliseconds diff) {
        const auto timestamp_ms = timestamp::timestamp_ms();
        extractor::OkxCandleExtractor extractor(timestamp_ms);
        const auto before = now - (diff+bar.time());

        constexpr std::size_t limit = 300;
        auto iter_after = bar.duration_cast(before) + bar.time_ticks(limit);
        auto iter_before = before;

        boost::asio::deadline_timer request_limit(m_ioc);
        request_limit.expires_from_now(boost::posix_time::milliseconds(0));
        while (true) {
            const auto req = std::format("/api/v5/market/history-candles?instId={}&before={}&bar={}{}&after={}&limit={}",
                to_string(instId),
                iter_before.count(),
                bar.count(),
                to_char(bar.resolution()),
                iter_after.count(),
                limit
            );

            co_await request_limit.async_wait();

            const auto message = co_await m_session.get(prepare_get_request(req));
            const auto json = boost::json::parse(message.body());
            const auto latest_timestamp = extractor.extract(json);
            if (!latest_timestamp.has_value()) {
                co_return std::unexpected(latest_timestamp.error());
            }

            iter_before = latest_timestamp.value();
            if (timestamp_ms > iter_after + bar.time_ticks(limit)) {
                iter_after += bar.time_ticks(limit);
            } else {
                iter_after = timestamp_ms;
            }

            const auto a = bar.duration_cast(timestamp_ms);
            const auto b = bar.duration_cast(iter_before)+bar.time();
            if (a <= b) {
                break;
            }

            request_limit.expires_from_now(boost::posix_time::milliseconds(10)); //Cause Rate Limit: 20 requests per 2 seconds
        }

        co_return extractor.final();
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::candles(const algo::Instrument instId) {
        const auto timestamp_ms = timestamp::timestamp_ms() - std::chrono::seconds(7);
        const auto req = std::format("/api/v5/market/candles?instId={}&before={}&limit=10", algo::to_string(instId), std::chrono::duration_cast<std::chrono::milliseconds>(timestamp_ms).count());
        const auto message = co_await m_session.get(prepare_get_request(req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<std::expected<algo::Balance, OkxError>> OkxConnector::balance(const algo::Currency ccy) {
        const auto req = std::format("/api/v5/asset/balances?ccy={}", to_string(ccy));
        const auto message = co_await m_session.get(prepare_get_request(req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::BalanceExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::AccountBalance, OkxError>> OkxConnector::account_balance(std::string_view ccy) {
        const auto req = std::format("/api/v5/account/balance?ccy={}", ccy);
        const auto message = co_await m_session.get(prepare_get_request(req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::AccountBalanceExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<std::vector<algo::Order>, OkxError>> OkxConnector::orders_pending() {
        const auto message = co_await m_session.get(prepare_get_request("/api/v5/trade/orders-pending"));
        const auto json = boost::json::parse(message.body());
        co_return extractor::PendingOrdersExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::Order, OkxError>> OkxConnector::place_order(const algo::Instrument instId, const algo::OrderType type, double amount, double price) {
        auto req = std::format(R"({{"instId":"{}","tdMode":"cash","side":"{}","ordType":"limit","sz":{},"px":{}}})", to_string(instId), to_string(type), amount, price);
        const auto message = co_await m_session.post(prepare_post_request("/api/v5/trade/order", std::move(req)));
        const auto json = boost::json::parse(message.body());
        const auto orderId = extractor::PlaceOrderExtractor::extract(json);
        if (!orderId.has_value()) {
            co_return std::unexpected(orderId.error());
        }

        co_return algo::Order(amount, price, orderId.value(), instId, type);
    }

    boost::asio::awaitable<std::expected<std::size_t, OkxError>> OkxConnector::cancel_order(const algo::Instrument instId, const std::size_t orderId) {
        auto req = std::format(R"({{"instId":"{}","ordId":"{}"}})", to_string(instId), orderId);
        const auto message = co_await m_session.post(prepare_post_request("/api/v5/trade/cancel-order", std::move(req)));
        const auto json = boost::json::parse(message.body());
        co_return extractor::CancelOrderExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::OrderState, OkxError>> OkxConnector::order_details(const algo::Instrument instId, std::size_t ordId) {
        const auto req = std::format("/api/v5/trade/order?instId={}&ordId={}", to_string(instId), ordId);
        const auto message = co_await m_session.get(prepare_get_request(req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::OrderDetailsExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::Ticker, OkxError>> OkxConnector::ticker(const algo::Instrument instId) {
        const auto req = std::format("/api/v5/market/ticker?instId={}", to_string(instId));
        const auto message = co_await m_session.get(prepare_get_request(req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::TickerExtractor::extract(json);
    }

    boost::asio::awaitable<boost::json::value> OkxConnector::orders_history(std::string_view instType) {
        const auto req = std::format("/api/v5/trade/orders-history?instType={}", instType);
        const auto message = co_await m_session.get(prepare_get_request(req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<OkxConnector> OkxConnector::create_connection(const algo::TradingMode mode, const Credentials& credentials, boost::asio::io_context& ioc) {
        auto session = co_await HttpClient::create("eea.okx.com", "443");
        co_await session.open_connection();
        co_return OkxConnector(std::move(session), credentials, ioc, mode);
    }

    HttpClient::str_request OkxConnector::prepare_get_request(const std::string& req) const {
        HttpClient::str_request http_req{boost::beast::http::verb::get, req, 11};
        const auto timestamp = timestamp::get_current_time_iso();
        const auto signature = create_signature(timestamp + "GET" + req, m_credentials.secret_key());
        prepare_credentials(http_req, timestamp, signature);
        return http_req;
    }

    HttpClient::str_request OkxConnector::prepare_post_request(const std::string_view url, std::string&& body) const {
        HttpClient::str_request http_req{boost::beast::http::verb::post, url, 11};
        const auto timestamp = timestamp::get_current_time_iso();

        std::stringstream ss;
        ss << timestamp << "POST" << url << body;
        const auto signature = create_signature(ss.str(), m_credentials.secret_key());
        prepare_credentials(http_req, timestamp, signature);
        http_req.body() = std::move(body);
        return http_req;
    }

    void OkxConnector::prepare_credentials(HttpClient::str_request& http_req, const std::string &timestamp, const std::string& signature) const {
        http_req.set("OK-ACCESS-KEY", m_credentials.api_key());
        http_req.set("OK-ACCESS-SIGN", signature);
        http_req.set("OK-ACCESS-TIMESTAMP", timestamp);
        http_req.set("OK-ACCESS-PASSPHRASE", m_credentials.passphrase());
        if (m_mode == algo::TradingMode::DEMO) {
            http_req.set("x-simulated-trading", "1");
        }
        http_req.keep_alive(true);
        http_req.set(boost::beast::http::field::content_type, "application/json");
    }
}
