#pragma once

#include <algorithm>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "adapter/bybit/Environment.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "live/bybit/BybitDataClient.h"
#include "live/bybit/BybitExecutionClient.h"
#include "live/venue/Venue.h"

namespace scoof::live::bybit {
    // Bybit, for a Node run live: its market data and its trading, in each of its environments; demo
    // trading's market data is mainnet's. Instruments are engine ids, as "BTCUSDT-LINEAR.BYBIT":
    // only their categories are loaded. The account is synced on each login.
    template<scoof::MarketData... Ts>
    class BybitVenue final: public Venue<Ts...> {
    public:
        using Node = typename Venue<Ts...>::Node;

        // `context` must outlive it.
        explicit BybitVenue(const io::IOContext& context) noexcept:
            _context(context) {}

        [[nodiscard]]
        std::string_view id() const noexcept override {
            return adapter::bybit::VENUE;
        }

        [[nodiscard]]
        VenueKeyVariables key_variables() const noexcept override {
            return {.key = "BYBIT_API_KEY", .secret = "BYBIT_API_SECRET"};
        }

        [[nodiscard]]
        bool supports(Environment) const noexcept override {
            return true;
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
                return std::unexpected(VenueError{VenueErrc::already_attached, "bybit is attached already"});
            }
            adapter::bybit::MarketFeedConfig market_config;
            market_config.environment = settings.environment;
            if (!instruments.empty()) {
                market_config.categories.clear();
            }
            for (const InstrumentId& instrument: instruments) {
                const auto symbol = adapter::bybit::bybit_symbol(instrument);
                if (!symbol) {
                    return std::unexpected(VenueError{VenueErrc::unknown_instrument, std::format("{} is no Bybit instrument id, as BTCUSDT-LINEAR.BYBIT", instrument.value())});
                }
                if (!std::ranges::contains(market_config.categories, symbol->category)) {
                    market_config.categories.push_back(symbol->category);
                }
            }
            auto market = https::HttpsClient::create(_context, {.host = std::string(adapter::bybit::market_rest_host(settings.environment))});
            auto trading = https::HttpsClient::create(_context, {.host = std::string(adapter::bybit::rest_host(settings.environment))});
            if (!market || !trading) {
                return std::unexpected(VenueError{VenueErrc::setup_failed, std::format("HTTPS: {}", (market ? trading.error() : market.error()).message())});
            }
            _market_http.emplace(std::move(*market));
            _trading_http.emplace(std::move(*trading));

            auto* data = node.add_data_client(std::make_unique<BybitDataClient<Ts...>>(_context, adapter::fetch_with(*_market_http), node.instruments(),
                                                                                      node.currencies(), std::move(market_config)));

            ExecutionClientConfig config;
            config.feed.credentials = {.key = settings.credentials.key, .secret = settings.credentials.secret};
            config.feed.environment = settings.environment;
            config.cancel_foreign_orders = settings.cancel_foreign_orders;
            _execution = node.add_execution_client(std::make_unique<BybitExecutionClient>(_context, adapter::send_with(*_trading_http), node.instruments(), node.currencies(), std::move(config),
                                                                                          client_callbacks<scoof::bybit::Wallet>(std::move(events))));
            if (data == nullptr || _execution == nullptr) {
                return std::unexpected(VenueError{VenueErrc::client_refused, "the engines refused a Bybit client: is one there already?"});
            }
            return {};
        }

    private:
        const io::IOContext& _context;
        // Market data and trading apart, so that orders never wait behind a history download.
        std::optional<https::HttpsClient> _market_http;
        std::optional<https::HttpsClient> _trading_http;
        BybitExecutionClient* _execution = nullptr; // the node's
    };
}
