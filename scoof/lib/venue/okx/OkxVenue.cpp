#include "OkxVenue.h"

#include <algorithm>
#include <format>
#include <memory>
#include <utility>

#include "common/RestFetch.h"
#include "live/okx/OkxDataClient.h"
#include "okx/Endpoints.h"
#include "okx/Symbology.h"

namespace scoof::robot {
    namespace {
        namespace okx = adapter::okx;
        namespace api = scoof::okx;

        // The type of OKX's `inst_id`: a swap ends in "-SWAP", a future in its delivery date,
        // as "BTC-USDT-250328", and a spot pair has neither, as "BTC-USDT".
        api::InstType inst_type_of(const std::string_view inst_id) noexcept {
            if (inst_id.ends_with("-SWAP")) {
                return api::InstType::Swap;
            }
            return std::ranges::count(inst_id, '-') == 2 ? api::InstType::Futures : api::InstType::Spot;
        }
    }

    std::expected<void, std::string> OkxVenue::attach(Node& node, const InstrumentId& instrument, const VenueSettings& settings, VenueEvents events) {
        if (_execution != nullptr) {
            return std::unexpected(std::string("okx is attached already"));
        }
        const auto inst_id = okx::inst_id(instrument);
        if (!inst_id) {
            return std::unexpected(std::format("{} is no OKX instrument id, as BTC-USDT-SWAP.OKX", instrument.value()));
        }
        if (!supports(settings.environment)) {
            return std::unexpected(std::string("OKX has no testnet; its demo is --env demo"));
        }
        if (settings.cancel_foreign_orders) {
            return std::unexpected(std::string("OKX's client does not sync the account's open orders, so cannot cancel those it did not place"));
        }
        const bool demo = settings.environment == Environment::demo;
        auto market = https::HttpsClient::create(_context, {.host = std::string(api::REST_HOST)});
        auto trading = https::HttpsClient::create(_context, {.host = std::string(api::REST_HOST)});
        if (!market || !trading) {
            return std::unexpected(std::format("HTTPS: {}", (market ? trading.error() : market.error()).message()));
        }
        _market_http.emplace(std::move(*market));
        _trading_http.emplace(std::move(*trading));

        okx::MarketFeedConfig market_config;
        market_config.inst_types = {inst_type_of(*inst_id)};
        market_config.demo = demo;
        auto* data = node.add_data_client(std::make_unique<live::okx::OkxDataClient<QuoteTick, TradeTick, Bar>>(
            _context, adapter::fetch_with(*_market_http), node.instruments(), node.currencies(), _contract_sizes, std::move(market_config)));

        live::okx::ExecutionClientConfig config;
        config.feed.credentials = {.key = settings.credentials.key, .secret = settings.credentials.secret, .passphrase = settings.credentials.passphrase};
        config.feed.demo = demo;
        _execution = node.add_execution_client(std::make_unique<live::okx::OkxExecutionClient>(_context, adapter::send_with(*_trading_http), node.instruments(),
                                                                                          node.currencies(), _contract_sizes, std::move(config),
                                                                                          client_callbacks<api::Account>(std::move(events))));
        if (data == nullptr || _execution == nullptr) {
            return std::unexpected(std::string("the engines refused an OKX client: is one there already?"));
        }
        return {};
    }
}
