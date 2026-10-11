#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "engine/data/DataClient.h"
#include "engine/data/DataType.h"
#include "engine/data/RequestData.h"
#include "model/DataTraits.h"
#include "sim/data/DataSource.h"

namespace scoof::sim {
    // The data engine's client in a backtest. The backtest pushes the data it replays into the
    // engine itself, subscribed to or not, so subscriptions only need a client to take them; this
    // one takes them all, as the default client. It answers requests for history from what was
    // replayed so far: what the strategy could have asked a venue for at that time.
    //
    // Keeps the newest `keep` items record() is given of each type and key, the oldest dropped
    // first, so that a replay of any length takes the memory of that many; none with 0.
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
            _history.clear();
        }

        void subscribe(const DataType<Ts...> /*type*/, const std::string_view /*key*/) override {}
        void unsubscribe(const DataType<Ts...> /*type*/, const std::string_view /*key*/) override {}

        // Answers at once: the items of the type and key asked for, from `start` to `end`, both
        // included, of those the newest `limit`, oldest first.
        void request(const DataRequestId id, const RequestData<Ts...>& request) override {
            std::vector<Data> answer;
            if (const auto it = _history.find({request.type.index(), std::string(request.key.view())}); it != _history.end()) {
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
            static_cast<void>(this->handle_response(id, answer));
        }

        // Keeps `item`, replayed, for the requests to come.
        void record(const Data& item) {
            if (_keep == 0) {
                return;
            }
            std::visit([&](const auto& typed) {
                using T = std::decay_t<decltype(typed)>;
                std::deque<Data>& kept = _history[{DataType<Ts...>::template of<T>().index(), std::string(DataTraits<T>::key(typed))}];
                if (kept.size() == _keep) {
                    kept.pop_front();
                }
                kept.push_back(item);
            }, item);
        }

    private:
        std::size_t _keep; // of each type and key
        std::map<std::pair<std::size_t, std::string>, std::deque<Data>> _history; // by type index and key, in time order
    };
}
