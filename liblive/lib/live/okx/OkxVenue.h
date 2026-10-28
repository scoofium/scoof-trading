#pragma once

#include <algorithm>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "adapter/okx/instrument/Symbology.h"
#include "connect/https/HttpsClient.h"
#include "io/IOContext.h"
#include "live/okx/OkxDataClient.h"
#include "live/okx/OkxExecutionClient.h"
#include "live/venue/Venue.h"
#include "protocol/okx/Endpoints.h"

namespace scoof::live::okx {
    // The type of OKX's `inst_id`: a swap ends in "-SWAP", a future in its delivery date, as
    // "BTC-USDT-250328", and a spot pair has neither, as "BTC-USDT".
    [[nodiscard]]
    constexpr scoof::okx::InstType inst_type_of(const std::string_view inst_id) noexcept {
        if (inst_id.ends_with("-SWAP")) {
            return scoof::okx::InstType::Swap;
        }
        return std::ranges::count(inst_id, '-') == 2 ? scoof::okx::InstType::Futures : scoof::okx::InstType::Spot;
    }

    // OKX, for a Node run live: its market data and its trading, live or on its demo, which has a
    // market of its own; it has no testnet. Instruments are engine ids, as "BTC-USDT-SWAP.OKX":
    // only their types are loaded, with linear contracts sized in the base currency.
    //
    // OKX's client does not sync the account: OKX sends the open positions on login, but not
    // the open orders, which cannot be canceled as foreign then.
    template<scoof::MarketData... Ts>
    class OkxVenue final: public Venue<Ts...> {
    public:
        using Node = typename Venue<Ts...>::Node;

        // `context` must outlive it.
        explicit OkxVenue(const io::IOContext& context) noexcept:
            _context(context) {}

        [[nodiscard]]
        std::string_view id() const noexcept override {
            return adapter::okx::VENUE;
        }

        [[nodiscard]]
        VenueKeyVariables key_variables() const noexcept override {
            return {.key = "OKX_API_KEY", .secret = "OKX_API_SECRET", .passphrase = "OKX_API_PASSPHRASE"};
        }

        [[nodiscard]]
        bool supports(const Environment environment) const noexcept override {
            return environment != Environment::testnet;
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
                return std::unexpected(VenueError{VenueErrc::already_attached, "okx is attached already"});
            }
            adapter::okx::MarketFeedConfig market_config;
            market_config.demo = settings.environment == Environment::demo;
            if (!instruments.empty()) {
                market_config.inst_types.clear();
            }
            for (const InstrumentId& instrument: instruments) {
                const auto inst_id = adapter::okx::inst_id(instrument);
                if (!inst_id) {
                    return std::unexpected(VenueError{VenueErrc::unknown_instrument, std::format("{} is no OKX instrument id, as BTC-USDT-SWAP.OKX", instrument.value())});
                }
                if (const auto type = inst_type_of(*inst_id); !std::ranges::contains(market_config.inst_types, type)) {
                    market_config.inst_types.push_back(type);
                }
            }
            if (!supports(settings.environment)) {
                return std::unexpected(VenueError{VenueErrc::unsupported, "OKX has no testnet, only its demo"});
            }
            if (settings.cancel_foreign_orders) {
                return std::unexpected(VenueError{VenueErrc::unsupported, "OKX's client does not sync the account's open orders, so cannot cancel those it did not place"});
            }
            auto market = https::HttpsClient::create(_context, {.host = std::string(scoof::okx::REST_HOST)});
            auto trading = https::HttpsClient::create(_context, {.host = std::string(scoof::okx::REST_HOST)});
            if (!market || !trading) {
                return std::unexpected(VenueError{VenueErrc::setup_failed, std::format("HTTPS: {}", (market ? trading.error() : market.error()).message())});
            }
            _market_http.emplace(std::move(*market));
            _trading_http.emplace(std::move(*trading));

            auto* data = node.add_data_client(std::make_unique<OkxDataClient<Ts...>>(_context, adapter::fetch_with(*_market_http), node.instruments(), node.currencies(),
                                                                                    _contract_sizes, std::move(market_config)));

            ExecutionClientConfig config;
            config.feed.credentials = {.key = settings.credentials.key, .secret = settings.credentials.secret, .passphrase = settings.credentials.passphrase};
            config.feed.demo = settings.environment == Environment::demo;
            _execution = node.add_execution_client(std::make_unique<OkxExecutionClient>(_context, adapter::send_with(*_trading_http), node.instruments(), node.currencies(),
                                                                                        _contract_sizes, std::move(config),
                                                                                        client_callbacks<scoof::okx::Account>(std::move(events))));
            if (data == nullptr || _execution == nullptr) {
                return std::unexpected(VenueError{VenueErrc::client_refused, "the engines refused an OKX client: is one there already?"});
            }
            return {};
        }

    private:
        const io::IOContext& _context;
        // Market data and trading apart, so that orders never wait behind a history download.
        std::optional<https::HttpsClient> _market_http;
        std::optional<https::HttpsClient> _trading_http;
        // What a contract is worth, which the clients size linear contracts by.
        adapter::okx::ContractSizes _contract_sizes;
        OkxExecutionClient* _execution = nullptr; // the node's
    };
}
