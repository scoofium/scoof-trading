#pragma once

#include <string_view>
#include <utility>
#include <vector>

#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "engine/data/DataClient.h"
#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/TypePack.h"

namespace scoof::live {
    // The engine's client of a venue's market data, for an engine with any of QuoteTick,
    // TradeTick, Bar, OrderBookDeltas, FundingRate and Liquidation among its data types; `Feed`, the venue's
    // MarketFeed, does the work. Its
    // id and venue are the venue's, so that the engine routes commands for the venue's
    // instruments to it. Each venue names its own, e.g. BybitDataClient.
    //
    // Historical requests for trades and bars are served from the venue's REST API; see request().
    template<typename Feed, scoof::MarketData... Ts>
    class FeedDataClient: public DataClient<Ts...> {
        using Base = DataClient<Ts...>;

    public:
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

        // Trades and bars come from the feed's history, later. Anything else is answered at once
        // with nothing: quotes and books, which venues keep no history of, or a key the venue
        // does not know.
        // A failed request is answered with nothing too, as the engine has no way to say why.
        void request(const DataRequestId id, const RequestData<Ts...>& request) override {
            const adapter::HistoryQuery query{.start = request.start, .end = request.end, .limit = request.limit};
            if constexpr (one_of<TradeTick, Ts...>) {
                if (request.type.template is<TradeTick>()
                    && _feed.request_trades(request.key.view(), query, [this, id](adapter::HistoryOutcome<TradeTick> outcome) { respond(id, outcome); })) {
                    return;
                }
            }
            if constexpr (one_of<Bar, Ts...>) {
                if (request.type.template is<Bar>() && _feed.request_bars(request.key.view(), query, [this, id](adapter::HistoryOutcome<Bar> outcome) { respond(id, outcome); })) {
                    return;
                }
            }
            static_cast<void>(this->handle_response(id, {}));
        }

        [[nodiscard]]
        const Feed& feed() const noexcept {
            return _feed;
        }

    protected:
        // A client of `venue`, whose feed is made of `args` and the client's callbacks.
        template<typename... Args>
        explicit FeedDataClient(const std::string_view venue, Args&&... args):
            Base(venue, venue),
            _feed(std::forward<Args>(args)..., callbacks()) {}

    private:
        typename Feed::Callbacks callbacks() {
            typename Feed::Callbacks out;
            if constexpr (one_of<QuoteTick, Ts...>) {
                out.on_quote = [this](const QuoteTick& quote) { static_cast<void>(this->handle_data(typename Base::Data(quote))); };
            }
            if constexpr (one_of<TradeTick, Ts...>) {
                out.on_trade = [this](const TradeTick& trade) { static_cast<void>(this->handle_data(typename Base::Data(trade))); };
            }
            if constexpr (one_of<Bar, Ts...>) {
                out.on_bar = [this](const Bar& bar) { static_cast<void>(this->handle_data(typename Base::Data(bar))); };
            }
            if constexpr (one_of<OrderBookDeltas, Ts...>) {
                out.on_book = [this](const OrderBookDeltas& deltas) { static_cast<void>(this->handle_data(typename Base::Data(deltas))); };
            }
            if constexpr (one_of<FundingRate, Ts...>) {
                out.on_funding = [this](const FundingRate& funding) { static_cast<void>(this->handle_data(typename Base::Data(funding))); };
            }
            if constexpr (one_of<Liquidation, Ts...>) {
                out.on_liquidation = [this](const Liquidation& liquidation) { static_cast<void>(this->handle_data(typename Base::Data(liquidation))); };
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
                    return;
                }
            }
            if constexpr (one_of<OrderBookDeltas, Ts...>) {
                if (type.template is<OrderBookDeltas>()) {
                    static_cast<void>(subscribe ? _feed.subscribe_book(key) : _feed.unsubscribe_book(key));
                    return;
                }
            }
            if constexpr (one_of<FundingRate, Ts...>) {
                if (type.template is<FundingRate>()) {
                    static_cast<void>(subscribe ? _feed.subscribe_funding(key) : _feed.unsubscribe_funding(key));
                    return;
                }
            }
            if constexpr (one_of<Liquidation, Ts...>) {
                if (type.template is<Liquidation>()) {
                    static_cast<void>(subscribe ? _feed.subscribe_liquidations(key) : _feed.unsubscribe_liquidations(key));
                }
            }
        }

        template<typename T>
        void respond(const DataRequestId id, const adapter::HistoryOutcome<T>& outcome) {
            std::vector<typename Base::Data> data;
            if (outcome) {
                data.reserve(outcome->size());
                for (const T& item: *outcome) {
                    data.emplace_back(item);
                }
            }
            static_cast<void>(this->handle_response(id, data));
        }

        Feed _feed;
    };
}
