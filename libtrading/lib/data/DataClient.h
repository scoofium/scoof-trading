#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "DataType.h"
#include "RequestData.h"

namespace scoof {
    template<MarketData... Ts>
    class DataEngine;

    /**
     * Adapter to one data source. Subclass it, override the hooks, and feed what arrives back
     * with handle_data() / handle_response(). The engine owns it from register_client() until
     * deregister_client() hands it back.
     */
    template<MarketData... Ts>
    class DataClient {
    public:
        using Data = std::variant<Ts...>;

        explicit DataClient(std::string id, std::optional<std::string> venue = std::nullopt) noexcept:
            _id(std::move(id)),
            _venue(std::move(venue)) {}

        virtual ~DataClient() = default;

        DataClient(const DataClient&) = delete;
        DataClient& operator=(const DataClient&) = delete;

        [[nodiscard]]
        std::string_view id() const noexcept {
            return _id;
        }

        /// Venue this client is routed for by default, if any.
        [[nodiscard]]
        const std::optional<std::string>& venue() const noexcept {
            return _venue;
        }

        /// True between register_client() and deregister_client().
        [[nodiscard]]
        bool is_registered() const noexcept {
            return _engine != nullptr;
        }

        virtual void start() = 0;
        virtual void stop() = 0;
        virtual void reset() = 0;

        virtual void subscribe(DataType<Ts...> type, std::string_view key) = 0;
        virtual void unsubscribe(DataType<Ts...> type, std::string_view key) = 0;
        /// Answer, now or later, with handle_response(id, ...).
        virtual void request(DataRequestId id, const RequestData<Ts...>& request) = 0;

    protected:
        /// Pushes live data into the engine. Returns false if it was dropped or the client is detached.
        bool handle_data(const Data& data) {
            return _engine != nullptr && _engine->process(data);
        }

        /// Returns false if the request is not pending or the client is detached.
        bool handle_response(const DataRequestId id, const std::span<const Data> data) {
            return _engine != nullptr && _engine->response(id, data);
        }

    private:
        friend class DataEngine<Ts...>;

        std::string _id;
        std::optional<std::string> _venue;
        DataEngine<Ts...>* _engine{};
    };
}
