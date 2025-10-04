#pragma once
#include "OkxMessages.h"
#include "net/HttpSession.h"


namespace core::okx {
    class OkxConnector final {
        using executor_with_default = HttpSession::executor_with_default;
        using tcp_stream = HttpSession::tcp_stream;
        using ssl_stream = HttpSession::ssl_stream;
        using str_response = HttpSession::str_response;

    public:
        explicit OkxConnector(HttpSession& session, std::string_view secret_key, std::string_view api_key, std::string_view passphrase) noexcept:
            m_session(session),
            m_secret_key(secret_key),
            m_api_key(api_key),
            m_passphrase(passphrase) {}

        /**
        * Get system time
        * Retrieve API server time.
        * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-system-time
        */
        boost::asio::awaitable<SystemTime> system_time() const;

        /**
         * Get instruments
         * Retrieve a list of instruments with open contracts.
         * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-instruments
         */
        boost::asio::awaitable<boost::json::value> instruments(std::string_view instType) const;

        boost::asio::awaitable<boost::json::value> currencies(std::string_view instType) const;
    private:
        HttpSession& m_session;
        std::string m_secret_key;
        std::string m_api_key;
        std::string m_passphrase;
    };
}
