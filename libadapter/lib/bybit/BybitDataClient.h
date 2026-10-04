#pragma once

#include <string_view>
#include <utility>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "TypePack.h"
#include "bar/Bar.h"
#include "bybit/MarketFeed.h"
#include "bybit/Symbology.h"
#include "data/DataClient.h"

namespace scoof::adapter::bybit {
    // The engine's client of Bybit's market data, for an engine with any of QuoteTick, TradeTick
    // and Bar among its data types; MarketFeed does the work. Its id and venue are "BYBIT", so
    // that the engine routes commands for Bybit's instruments to it.
    //
    // Historical requests are not served yet: each is answered at once, with nothing.
    template<scoof::MarketData... Ts>
    class BybitDataClient final: public DataClient<Ts...> {
        using Base = DataClient<Ts...>;

    public:
        // `instruments` and `currencies`, which the instrument lists go into, must outlive it.
        BybitDataClient(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config = {}):
            Base(VENUE, VENUE),
            _feed(context, std::move(fetch), instruments, currencies, std::move(config), callbacks()) {}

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

        void request(const DataRequestId id, const RequestData<Ts...>&) override {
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

        MarketFeed _feed;
    };
}
