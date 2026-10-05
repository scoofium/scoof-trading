#pragma once

#include <string_view>
#include <utility>
#include <vector>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "TypePack.h"
#include "bar/Bar.h"
#include "common/HistoryError.h"
#include "common/HistoryOutcome.h"
#include "common/HistoryQuery.h"
#include "data/DataClient.h"
#include "okx/ContractSizes.h"
#include "okx/MarketFeed.h"
#include "okx/Symbology.h"

namespace scoof::adapter::okx {
    // The engine's client of OKX's market data, for an engine with any of QuoteTick, TradeTick
    // and Bar among its data types; MarketFeed does the work. Its id and venue are "OKX", so
    // that the engine routes commands for OKX's instruments to it.
    //
    // Historical requests for trades and bars are served from OKX's REST API; see request().
    template<scoof::MarketData... Ts>
    class OkxDataClient final: public DataClient<Ts...> {
        using Base = DataClient<Ts...>;

    public:
        // The registries, which the instrument lists go into, must outlive it.
        OkxDataClient(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes,
                      MarketFeedConfig config = {}):
            Base(VENUE, VENUE),
            _feed(context, std::move(fetch), instruments, currencies, contract_sizes, std::move(config), callbacks()) {}

        void start() override {
            _feed.start();
        }

        void stop() override {
            _feed.stop();
        }

        void reset() override {
            _feed.reset();
        }

        void subscribe(const DataType<Ts...> type, const std::string_view key) override {
            change(type, key, true);
        }

        void unsubscribe(const DataType<Ts...> type, const std::string_view key) override {
            change(type, key, false);
        }

        // Trades and bars come from MarketFeed's history, later. Anything else is answered at
        // once with nothing: quotes, which OKX keeps no history of, or a key it does not know.
        // A failed request is answered with nothing too, as the engine has no way to say why.
        void request(const DataRequestId id, const RequestData<Ts...>& request) override {
            const HistoryQuery query{.start = request.start, .end = request.end, .limit = request.limit};
            if constexpr (one_of<TradeTick, Ts...>) {
                if (request.type.template is<TradeTick>()
                    && _feed.request_trades(request.key.view(), query, [this, id](HistoryOutcome<TradeTick> outcome) { respond(id, outcome); })) {
                    return;
                }
            }
            if constexpr (one_of<Bar, Ts...>) {
                if (request.type.template is<Bar>() && _feed.request_bars(request.key.view(), query, [this, id](HistoryOutcome<Bar> outcome) { respond(id, outcome); })) {
                    return;
                }
            }
            static_cast<void>(this->handle_response(id, {}));
        }

        [[nodiscard]]
        const MarketFeed& feed() const noexcept {
            return _feed;
        }

    private:
        MarketFeedCallbacks callbacks() {
            MarketFeedCallbacks out;
            if constexpr (one_of<QuoteTick, Ts...>) {
                out.on_quote = [this](const QuoteTick& quote) { static_cast<void>(this->handle_data(typename Base::Data(quote))); };
            }
            if constexpr (one_of<TradeTick, Ts...>) {
                out.on_trade = [this](const TradeTick& trade) { static_cast<void>(this->handle_data(typename Base::Data(trade))); };
            }
            if constexpr (one_of<Bar, Ts...>) {
                out.on_bar = [this](const Bar& bar) { static_cast<void>(this->handle_data(typename Base::Data(bar))); };
            }
            return out;
        }

        // Keys the feed rejects, and types it does not serve, are ignored: the engine's
        // DataClient interface has no way to refuse a subscription.
        void change(const DataType<Ts...> type, const std::string_view key, const bool subscribe) {
            if constexpr (one_of<QuoteTick, Ts...>) {
                if (type.template is<QuoteTick>()) {
                    static_cast<void>(subscribe ? _feed.subscribe_quotes(key) : _feed.unsubscribe_quotes(key));
                    return;
                }
            }
            if constexpr (one_of<TradeTick, Ts...>) {
                if (type.template is<TradeTick>()) {
                    static_cast<void>(subscribe ? _feed.subscribe_trades(key) : _feed.unsubscribe_trades(key));
                    return;
                }
            }
            if constexpr (one_of<Bar, Ts...>) {
                if (type.template is<Bar>()) {
                    static_cast<void>(subscribe ? _feed.subscribe_bars(key) : _feed.unsubscribe_bars(key));
                }
            }
        }

        template<typename T>
        void respond(const DataRequestId id, const HistoryOutcome<T>& outcome) {
            std::vector<typename Base::Data> data;
            if (outcome) {
                data.reserve(outcome->size());
                for (const T& item: *outcome) {
                    data.emplace_back(item);
                }
            }
            static_cast<void>(this->handle_response(id, data));
        }

        MarketFeed _feed;
    };
}
