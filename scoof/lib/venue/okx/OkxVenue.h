#pragma once

#include <optional>

#include "https/HttpsClient.h"
#include "io/IOContext.h"
#include "okx/ContractSizes.h"
#include "okx/OkxExecutionClient.h"
#include "robot/Venue.h"

namespace scoof::robot {
    // OKX, for the robot: its market data and its trading, live or on its demo, which has a
    // market of its own; it has no testnet. Instruments are engine ids, as "BTC-USDT-SWAP.OKX":
    // only their type is loaded, with linear contracts sized in the base currency.
    //
    // OKX's client does not sync the account: OKX sends the open positions on login, but not
    // the open orders, which cannot be canceled as foreign then.
    class OkxVenue final: public Venue {
    public:
        // `context` must outlive it.
        explicit OkxVenue(const io::IOContext& context) noexcept:
            _context(context) {}

        [[nodiscard]]
        std::string_view name() const noexcept override {
            return "okx";
        }

        [[nodiscard]]
        VenueKeyVariables key_variables() const noexcept override {
            return {.key = "OKX_API_KEY", .secret = "OKX_API_SECRET", .passphrase = "OKX_API_PASSPHRASE"};
        }

        [[nodiscard]]
        std::string_view default_instrument() const noexcept override {
            return "BTC-USDT-SWAP.OKX";
        }

        [[nodiscard]]
        bool supports(const Environment environment) const noexcept override {
            return environment != Environment::testnet;
        }

        [[nodiscard]]
        std::expected<void, std::string> attach(Node& node, const InstrumentId& instrument, const VenueSettings& settings, VenueEvents events) override;

        [[nodiscard]]
        const adapter::ExecutionClientStats* stats() const noexcept override {
            return _execution ? &_execution->stats() : nullptr;
        }

    private:
        const io::IOContext& _context;
        std::optional<https::HttpsClient> _market_http;
        std::optional<https::HttpsClient> _trading_http;
        // What a contract is worth, which the clients size linear contracts by.
        adapter::okx::ContractSizes _contract_sizes;
        adapter::okx::OkxExecutionClient* _execution = nullptr; // the node's
    };
}
