#pragma once

#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>

#include "adapter/binance/Environment.h"
#include "adapter/binance/instrument/Symbology.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "live/binance/BinanceDataClient.h"
#include "live/binance/BinanceExecutionClient.h"
#include "live/venue/Venue.h"

namespace scoof::live::binance {
    // Binance's USDⓈ-M futures, for a Node run live: their market data and their trading, on
    // mainnet or the testnet, which Binance calls its demo trading but which has keys and hosts
    // of its own, as a testnet has; there is no demo of mainnet's keys. Instruments are engine
    // ids, as "BTCUSDT-LINEAR.BINANCE". The account is synced on each login, and must be in
    // one-way mode.
    template<scoof::MarketData... Ts>
    class BinanceVenue final: public Venue<Ts...> {
    public:
        using Node = typename Venue<Ts...>::Node;

        // `context` must outlive it.
        explicit BinanceVenue(const io::IOContext& context) noexcept:
            _context(context) {}

        [[nodiscard]]
        std::string_view id() const noexcept override {
            return adapter::binance::VENUE;
        }

        [[nodiscard]]
        VenueKeyVariables key_variables() const noexcept override {
            return {.key = "BINANCE_API_KEY", .secret = "BINANCE_API_SECRET"};
        }

        [[nodiscard]]
        bool supports(const Environment environment) const noexcept override {
            return adapter::binance::has_environment(environment);
        }

        [[nodiscard]]
        const ExecutionClientStats* stats() const noexcept override {
            return _execution ? &_execution->stats() : nullptr;
        }

    protected:
        [[nodiscard]]
        std::expected<void, VenueError> attach_configured(Node& node, const std::span<const InstrumentId> instruments, const VenueSettings& settings,
                                                           VenueEvents events) override {
            if (_execution != nullptr) {
                return std::unexpected(VenueError{VenueErrc::already_attached, "binance is attached already"});
            }
            if (!supports(settings.environment)) {
                return std::unexpected(VenueError{VenueErrc::unsupported, "Binance has no demo, only its testnet"});
            }
            for (const InstrumentId& instrument: instruments) {
                if (!adapter::binance::binance_symbol(instrument)) {
                    return std::unexpected(
                        VenueError{VenueErrc::unknown_instrument, std::format("{} is no Binance instrument id, as BTCUSDT-LINEAR.BINANCE", instrument.value())});
                }
            }
            auto market = https::HttpsClient::create(_context, {.host = std::string(adapter::binance::rest_host(settings.environment))});
            auto trading = https::HttpsClient::create(_context, {.host = std::string(adapter::binance::rest_host(settings.environment))});
            if (!market || !trading) {
                return std::unexpected(VenueError{VenueErrc::setup_failed, std::format("HTTPS: {}", (market ? trading.error() : market.error()).message())});
            }
            _market_http.emplace(std::move(*market));
            _trading_http.emplace(std::move(*trading));
            adapter::binance::MarketFeedConfig market_config;
            market_config.environment = settings.environment;
            auto* data = node.add_data_client(std::make_unique<BinanceDataClient<Ts...>>(_context, adapter::fetch_with(*_market_http), node.instruments(),
                                                                                        node.currencies(), std::move(market_config)));
            ExecutionClientConfig config;
            config.feed.credentials = {.key = settings.credentials.key, .secret = settings.credentials.secret};
            config.feed.environment = settings.environment;
            config.cancel_foreign_orders = settings.cancel_foreign_orders;
            _execution = node.add_execution_client(std::make_unique<BinanceExecutionClient>(_context, adapter::send_with(*_trading_http), node.instruments(),
                                                                                            node.currencies(), std::move(config),
                                                                                            client_callbacks<scoof::binance::AccountUpdate>(std::move(events))));
            if (data == nullptr || _execution == nullptr) {
                return std::unexpected(VenueError{VenueErrc::client_refused, "the engines refused a Binance client: is one there already?"});
            }
            return {};
        }

    private:
        const io::IOContext& _context;
        // Market data and trading apart, so that orders never wait behind a history download.
        std::optional<https::HttpsClient> _market_http;
        std::optional<https::HttpsClient> _trading_http;
        BinanceExecutionClient* _execution = nullptr; // the node's
    };
}
