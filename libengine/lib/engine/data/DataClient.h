#pragma once

#include <optional>
#include <span>
#include <string_view>
#include <variant>

#include "engine/data/DataType.h"
#include "engine/data/RequestData.h"
#include "tools/str/CString.h"

namespace scoof {
    template<MarketData... Ts>
    class DataEngine;

    // Adapter to one data source. Subclass it, override the hooks, and feed what arrives back
    // with handle_data() / handle_response(). The engine owns it from register_client() until
    // deregister_client() hands it back.
    template<MarketData... Ts>
    class DataClient {
    public:
        using Data = std::variant<Ts...>;

        explicit DataClient(const std::string_view id, const std::optional<std::string_view> venue = std::nullopt):
            _id(id),
            _venue(venue) {}

        virtual ~DataClient() = default;

        DataClient(const DataClient&) = delete;
        DataClient& operator=(const DataClient&) = delete;

        [[nodiscard]]
        std::string_view id() const noexcept {
            return _id.view();
        }

        // Venue this client is routed for by default, if any.
        [[nodiscard]]
        std::optional<std::string_view> venue() const noexcept {
            if (!_venue) {
                return std::nullopt;
            }

            return _venue->view();
        }

        // True between register_client() and deregister_client().
        [[nodiscard]]
        bool is_registered() const noexcept {
            return _engine != nullptr;
        }

        virtual void start() = 0;
        virtual void stop() = 0;
        virtual void reset() = 0;

        // Whether this client serves (`type`, `key`) whatever venue a command names, such as bars
        // it builds itself; commands and requests without a client id go to it then. None by default.
        [[nodiscard]]
        virtual bool claims(DataType<Ts...> /*type*/, std::string_view /*key*/) const {
            return false;
        }

        virtual void subscribe(DataType<Ts...> type, std::string_view key) = 0;
        virtual void unsubscribe(DataType<Ts...> type, std::string_view key) = 0;
        // Answer, now or later, with handle_response(id, ...).
        virtual void request(DataRequestId id, const RequestData<Ts...>& request) = 0;

    protected:
        // Pushes live data into the engine. Returns false if it was dropped or the client is detached.
        bool handle_data(const Data& data) {
            return _engine != nullptr && _engine->process(data);
        }

        // Returns false if the request is not pending or the client is detached.
        bool handle_response(const DataRequestId id, const std::span<const Data> data) {
            return _engine != nullptr && _engine->response(id, data);
        }

    private:
        friend class DataEngine<Ts...>;

        CString<> _id; // copied into the engine's routing tables without allocating
        std::optional<CString<>> _venue;
        DataEngine<Ts...>* _engine{};
    };
}
