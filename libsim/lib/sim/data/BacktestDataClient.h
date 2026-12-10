#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "engine/data/DataClient.h"
#include "engine/data/DataType.h"
#include "engine/data/RequestData.h"
#include "model/DataTraits.h"
#include "sim/data/DataSource.h"
#include "tools/str/CString.h"
#include "tools/str/CStringMap.h"

namespace scoof::sim {
    // The data engine's client in a backtest. The backtest pushes the data it replays into the
    // engine itself, subscribed to or not, so subscriptions only need a client to take them; this
    // one takes them all, as the default client. It answers requests for history from what was
    // replayed so far: what the strategy could have asked a venue for at that time.
    //
    // Keeps the newest `keep` items record() is given of each type and key, the oldest dropped
    // first, so that a replay of any length takes the memory of that many; none with 0.
    //
    // Of the backtest's thread, as its data engine is.
    template<MarketData... Ts>
    class BacktestDataClient final: public DataClient<Ts...> {
        using Base = DataClient<Ts...>;

    public:
        using Data = std::variant<Ts...>;

        // Its client id.
        static constexpr std::string_view ID = "BACKTEST";

        explicit BacktestDataClient(const std::size_t keep):
            Base(ID),
            _keep(keep) {}

        void start() override {}
        void stop() override {}

        void reset() override {
            for (Kept& kept: _history) {
                kept.clear();
            }
        }

        void subscribe(const DataType<Ts...> /*type*/, const std::string_view /*key*/) override {}
        void unsubscribe(const DataType<Ts...> /*type*/, const std::string_view /*key*/) override {}

        // Answers at once: the items of the type and key asked for, from `start` to `end`, both
        // included, of those the newest `limit`, oldest first.
        void request(const DataRequestId id, const RequestData<Ts...>& request) override {
            std::vector<Data> answer;
            const Kept& kept = _history[request.type.index()];
            if (const auto it = kept.find(request.key.view()); it != kept.end()) {
                for (const Data& item: it->second) {
                    const auto at = time_of(item);
                    if ((!request.start || at >= *request.start) && (!request.end || at <= *request.end)) {
                        answer.push_back(item);
                    }
                }
            }
            if (request.limit && answer.size() > *request.limit) {
                answer.erase(answer.begin(), answer.end() - static_cast<std::ptrdiff_t>(*request.limit));
            }
            this->handle_response(id, answer);
        }

        // Keeps `item`, replayed, for the requests to come, and gives it back as kept: taken
        // over, not copied, an order book's update being as large as it is. What it gives is
        // there until the next record() or reset(); `item` itself, untouched, when none is kept.
        [[nodiscard]]
        const Data& record(Data&& item) {
            if (_keep == 0) {
                return item;
            }
            std::deque<Data>& items = std::visit([&](const auto& typed) -> std::deque<Data>& {
                using T = std::decay_t<decltype(typed)>;
                Kept& kept = _history[DataType<Ts...>::template of<T>().index()];
                const auto& made = DataTraits<T>::key(typed); // a string of its own, of some types
                const std::string_view key = made;
                const auto it = kept.find(key);
                return it != kept.end() ? it->second : kept.try_emplace(CString<>(key)).first->second;
            }, item);
            if (items.size() == _keep) {
                items.pop_front();
            }
            return items.emplace_back(std::move(item));
        }

    private:
        std::size_t _keep; // of each type and key
        using Kept = CStringMap<std::deque<Data>>; // a type's items by key, in time order

        std::array<Kept, sizeof...(Ts)> _history; // by type index
    };
}
