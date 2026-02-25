#include "BybitConnector.h"

#include <iostream>
#include <boost/asio/deadline_timer.hpp>

#include "utils/Crypto.h"
#include "BybitDataExtractor.h"
#include "utils/Timestamp.h"
#include <boost/log/trivial.hpp>

#include "utils/Error.h"


namespace core::bybit {
    static std::string create_signature(const std::string& message, const std::string_view secret_key) {
        const auto hmac_digest = crypto::hmac_sha256(message, secret_key);
        return crypto::hex_encode(hmac_digest, SHA256_DIGEST_LENGTH);
    }

    BybitConnector::BybitConnector(HttpClient &&session, const Credentials &credentials, boost::asio::io_context& ioc, algo::TradingMode mode):
        m_session(std::move(session)),
        m_credentials(credentials),
        m_ioc(ioc),
        m_mode(mode) {}

    std::string_view BybitConnector::instrument_to_symbol(const algo::Instrument inst) {
        switch (inst) {
            case algo::Instrument::BTC_EUR: return "BTCEUR";
            case algo::Instrument::ETH_EUR: return "ETHEUR";
            default: std::unreachable();
        }
    }

    std::string BybitConnector::interval_to_string(const algo::TimeBar bar) {
        // Bybit intervals: 1,3,5,15,30,60,120,240,360,720,D,M,W
        const auto count = bar.count();
        switch (bar.resolution()) {
            case algo::TimeResolution::SEC:
                // Bybit doesn't support second intervals, use 1 minute
                return "1";
            case algo::TimeResolution::MIN:
                return std::to_string(count);
            case algo::TimeResolution::HOUR:
                return std::to_string(count * 60);
            case algo::TimeResolution::DAY:
                return "D";
            default: std::unreachable();
        }
    }

    boost::asio::awaitable<std::expected<algo::SystemTime, BybitError>> BybitConnector::system_time() {
        const auto response = co_await m_session.get("/v5/market/time");
        const auto json = boost::json::parse(response.body());
        co_return extractor::SystemTimeExtractor::extract(json);
    }

    boost::asio::awaitable<boost::json::value> BybitConnector::instruments(std::string_view category) {
        const auto req = std::format("/v5/market/instruments-info?category={}", category);
        const auto message = co_await m_session.get(req);
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<std::expected<algo::Candles, BybitError>> BybitConnector::history_candles(const algo::Instrument instId, algo::TimeBar bar, const std::chrono::milliseconds now, const std::chrono::milliseconds diff) {
        const auto timestamp_ms = timestamp::timestamp_ms();
        extractor::BybitCandleExtractor extractor(timestamp_ms);
        const auto before = now - (diff+bar.time());

        constexpr std::size_t limit = 200; // Bybit max limit is 200
        auto iter_after = bar.duration_cast(before) + bar.time_ticks(limit);
        auto iter_before = before;

        boost::asio::deadline_timer request_limit(m_ioc);
        request_limit.expires_from_now(boost::posix_time::milliseconds(0));
        while (true) {
            // Bybit kline endpoint: /v5/market/kline?category=spot&symbol=BTCEUR&interval=1&start=&end=&limit=
            const auto req = std::format("category=spot&symbol={}&interval={}&start={}&end={}&limit={}",
                instrument_to_symbol(instId),
                interval_to_string(bar),
                iter_before.count(),
                iter_after.count(),
                limit
            );

            co_await request_limit.async_wait();

            const auto message = co_await m_session.get(prepare_get_request("/v5/market/kline", req));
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

            request_limit.expires_from_now(boost::posix_time::milliseconds(50)); // Bybit rate limit is 10 req/s
        }

        co_return extractor.final();
    }

    boost::asio::awaitable<boost::json::value> BybitConnector::candles(const algo::Instrument instId) {
        const auto timestamp_ms = timestamp::timestamp_ms() - std::chrono::seconds(7);
        const auto req = std::format("category=spot&symbol={}&interval=1&end={}&limit=10",
            instrument_to_symbol(instId),
            std::chrono::duration_cast<std::chrono::milliseconds>(timestamp_ms).count());
        const auto message = co_await m_session.get(prepare_get_request("/v5/market/kline", req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<std::expected<algo::Balance, BybitError>> BybitConnector::balance(const algo::Currency ccy) {
        const auto req = std::format("accountType=UNIFIED&coin={}", to_string(ccy));
        const auto message = co_await m_session.get(prepare_get_request("/v5/account/wallet-balance", req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::BalanceExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::AccountBalance, BybitError>> BybitConnector::account_balance(std::string_view ccy) {
        const auto req = std::format("accountType=UNIFIED&coin={}", ccy);
        const auto message = co_await m_session.get(prepare_get_request("/v5/account/wallet-balance", req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::AccountBalanceExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<std::vector<algo::Order>, BybitError>> BybitConnector::orders_pending() {
        const auto message = co_await m_session.get(prepare_get_request("/v5/order/realtime", "category=spot"));
        std::cout << message.body() << std::endl;
        const auto json = boost::json::parse(message.body());
        co_return extractor::PendingOrdersExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::Order, BybitError>> BybitConnector::place_order(const algo::Instrument instId, const algo::OrderType type, double amount, double price) {
        const auto side = (type == algo::OrderType::BUY) ? "Buy" : "Sell";
        auto req = std::format(R"({{"category":"spot","symbol":"{}","side":"{}","orderType":"Limit","qty":"{}","price":"{}"}})",
            instrument_to_symbol(instId), side, amount, price);
        const auto message = co_await m_session.post(prepare_post_request("/v5/order/create", std::move(req)));
        const auto json = boost::json::parse(message.body());
        const auto orderId = extractor::PlaceOrderExtractor::extract(json);
        if (!orderId.has_value()) {
            co_return std::unexpected(orderId.error());
        }

        co_return algo::Order(amount, price, orderId.value(), instId, type);
    }

    boost::asio::awaitable<std::expected<std::size_t, BybitError>> BybitConnector::cancel_order(const algo::Instrument instId, const std::size_t orderId) {
        auto req = std::format(R"({{"category":"spot","symbol":"{}","orderId":"{}"}})", instrument_to_symbol(instId), orderId);
        const auto message = co_await m_session.post(prepare_post_request("/v5/order/cancel", std::move(req)));
        const auto json = boost::json::parse(message.body());
        co_return extractor::CancelOrderExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::OrderState, BybitError>> BybitConnector::order_details(const algo::Instrument instId, std::size_t ordId) {
        const auto req = std::format("category=spot&symbol={}&orderId={}", instrument_to_symbol(instId), ordId);
        const auto message = co_await m_session.get(prepare_get_request("/v5/order/realtime", req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::OrderDetailsExtractor::extract(json);
    }

    boost::asio::awaitable<std::expected<algo::Ticker, BybitError>> BybitConnector::ticker(const algo::Instrument instId) {
        const auto req = std::format("category=spot&symbol={}", instrument_to_symbol(instId));
        const auto message = co_await m_session.get(prepare_get_request("/v5/market/tickers", req));
        const auto json = boost::json::parse(message.body());
        co_return extractor::TickerExtractor::extract(json);
    }

    boost::asio::awaitable<boost::json::value> BybitConnector::orders_history(std::string_view category) {
        const auto req = std::format("category={}", category);
        const auto message = co_await m_session.get(prepare_get_request("/v5/order/history", req));
        co_return boost::json::parse(message.body());
    }

    boost::asio::awaitable<BybitConnector> BybitConnector::create_connection(const algo::TradingMode mode, const Credentials& credentials, boost::asio::io_context& ioc) {
        const char* host = (mode == algo::TradingMode::DEMO) ? "api-testnet.bybit.com" : "api.bybit.com";
        auto session = co_await HttpClient::create(host, "443");
        co_await session.open_connection();
        co_return BybitConnector(std::move(session), credentials, ioc, mode);
    }

    HttpClient::str_request BybitConnector::prepare_get_request(const std::string& url, const std::string& req) const {
        HttpClient::str_request http_req{boost::beast::http::verb::get, url + '?' + req, 11};

        const auto timestamp = std::to_string(timestamp::timestamp_ms().count());
        const auto sign_payload = timestamp + std::string(m_credentials.api_key()) + std::string(RECV_WINDOW) + req;
        const auto signature = create_signature(sign_payload, m_credentials.secret_key());
        prepare_credentials(http_req, timestamp, signature);
        std::cout << http_req << std::endl;
        return http_req;
    }

    HttpClient::str_request BybitConnector::prepare_post_request(const std::string_view url, std::string&& body) const {
        HttpClient::str_request http_req{boost::beast::http::verb::post, url, 11};

        const auto timestamp = std::to_string(timestamp::timestamp_ms().count());
        // For POST: timestamp + api_key + recv_window + body
        const auto sign_payload = timestamp + std::string(m_credentials.api_key()) + std::string(RECV_WINDOW) + body;
        const auto signature = create_signature(sign_payload, m_credentials.secret_key());
        prepare_credentials(http_req, timestamp, signature);
        http_req.body() = std::move(body);
        return http_req;
    }

    void BybitConnector::prepare_credentials(HttpClient::str_request& http_req, const std::string &timestamp, const std::string& signature) const {
        const char* host = (m_mode == algo::TradingMode::DEMO) ? "api-testnet.bybit.com" : "api.bybit.com";
        http_req.set(boost::beast::http::field::host, host);
        http_req.set("X-BAPI-SIGN", signature);
        http_req.set("X-BAPI-API-KEY", m_credentials.api_key());
        http_req.set("X-BAPI-SIGN-TYPE", "2");
        http_req.set("X-BAPI-TIMESTAMP", timestamp);
        http_req.set("X-BAPI-RECV-WINDOW", RECV_WINDOW);
    }
}
