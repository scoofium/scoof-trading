#include "BybitVenue.h"

#include <format>
#include <memory>
#include <utility>

#include "bybit/Environment.h"
#include "bybit/Symbology.h"
#include "common/RestFetch.h"
#include "live/bybit/BybitDataClient.h"

namespace scoof::robot {
    namespace {
        namespace bybit = adapter::bybit;

        bybit::Environment environment_of(const Environment environment) noexcept {
            switch (environment) {
                case Environment::mainnet:
                    return bybit::Environment::mainnet;
                case Environment::testnet:
                    return bybit::Environment::testnet;
                case Environment::demo:
                    return bybit::Environment::demo;
            }
            return bybit::Environment::demo;
        }
    }

    std::expected<void, std::string> BybitVenue::attach(Node& node, const InstrumentId& instrument, const VenueSettings& settings, VenueEvents events) {
        if (_execution != nullptr) {
            return std::unexpected(std::string("bybit is attached already"));
        }
        const auto symbol = bybit::bybit_symbol(instrument);
        if (!symbol) {
            return std::unexpected(std::format("{} is no Bybit instrument id, as BTCUSDT-LINEAR.BYBIT", instrument.value()));
        }
        const bybit::Environment environment = environment_of(settings.environment);
        auto market = https::HttpsClient::create(_context, {.host = std::string(bybit::market_rest_host(environment))});
        auto trading = https::HttpsClient::create(_context, {.host = std::string(bybit::rest_host(environment))});
        if (!market || !trading) {
            return std::unexpected(std::format("HTTPS: {}", (market ? trading.error() : market.error()).message()));
        }
        _market_http.emplace(std::move(*market));
        _trading_http.emplace(std::move(*trading));

        auto* data = node.add_data_client(std::make_unique<live::bybit::BybitDataClient<QuoteTick, TradeTick, Bar>>(
            _context, adapter::fetch_with(*_market_http), node.instruments(), node.currencies(),
            bybit::MarketFeedConfig{.categories = {symbol->category}, .environment = environment}));

        live::bybit::ExecutionClientConfig config;
        config.feed.credentials = {.key = settings.credentials.key, .secret = settings.credentials.secret};
        config.feed.environment = environment;
        config.cancel_foreign_orders = settings.cancel_foreign_orders;
        _execution = node.add_execution_client(std::make_unique<live::bybit::BybitExecutionClient>(
            _context, adapter::send_with(*_trading_http), node.instruments(), std::move(config), client_callbacks<scoof::bybit::Wallet>(std::move(events))));
        if (data == nullptr || _execution == nullptr) {
            return std::unexpected(std::string("the engines refused a Bybit client: is one there already?"));
        }
        return {};
    }
}
