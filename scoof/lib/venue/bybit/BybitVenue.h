#pragma once

#include <optional>

#include "bybit/BybitExecutionClient.h"
#include "https/HttpsClient.h"
#include "io/IOContext.h"
#include "robot/Venue.h"

namespace scoof::robot {
    // Bybit, for the robot: its market data and its trading, in each of its environments; demo
    // trading's market data is mainnet's. Instruments are engine ids, as "BTCUSDT-LINEAR.BYBIT":
    // only their category is loaded. The account is synced on each login.
    class BybitVenue final: public Venue {
    public:
        // `context` must outlive it.
        explicit BybitVenue(const io::IOContext& context) noexcept:
            _context(context) {}

        [[nodiscard]]
        std::string_view name() const noexcept override {
            return "bybit";
        }

        [[nodiscard]]
        VenueKeyVariables key_variables() const noexcept override {
            return {.key = "BYBIT_API_KEY", .secret = "BYBIT_API_SECRET"};
        }

        [[nodiscard]]
        std::string_view default_instrument() const noexcept override {
            return "BTCUSDT-LINEAR.BYBIT";
        }

        [[nodiscard]]
        bool supports(Environment) const noexcept override {
            return true;
        }

        [[nodiscard]]
        std::expected<void, std::string> attach(Node& node, const InstrumentId& instrument, const VenueSettings& settings, VenueEvents events) override;

        [[nodiscard]]
        const adapter::ExecutionClientStats* stats() const noexcept override {
            return _execution ? &_execution->stats() : nullptr;
        }

    private:
        const io::IOContext& _context;
        // Market data and trading apart, so that orders never wait behind a history download.
        std::optional<https::HttpsClient> _market_http;
        std::optional<https::HttpsClient> _trading_http;
        adapter::bybit::BybitExecutionClient* _execution = nullptr; // the node's
    };
}
