#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "DataTraits.h"

namespace scoof::sim {
    // When `data` happened at the venue: the time a backtest replays it at.
    template<MarketData... Ts>
    [[nodiscard]]
    std::chrono::milliseconds time_of(const std::variant<Ts...>& data) {
        return std::visit([](const auto& item) { return item.ts_event(); }, data);
    }

    // Market data for a backtest, in the order it happened: by ts_event, never decreasing.
    template<MarketData... Ts>
    class DataSource {
    public:
        using Data = std::variant<Ts...>;

        virtual ~DataSource() = default;

        // The next item; nothing once there is none.
        [[nodiscard]]
        virtual std::optional<Data> next() = 0;
    };

    // Items held in memory, put in time order, those of one time in the order given.
    template<MarketData... Ts>
    class VectorSource final: public DataSource<Ts...> {
    public:
        using Data = std::variant<Ts...>;

        explicit VectorSource(std::vector<Data> items):
            _items(std::move(items)) {
            std::ranges::stable_sort(_items, {}, [](const Data& item) { return time_of(item); });
        }

        [[nodiscard]]
        std::optional<Data> next() override {
            if (_next == _items.size()) {
                return std::nullopt;
            }
            return _items[_next++];
        }

    private:
        std::vector<Data> _items;
        std::size_t _next = 0;
    };
}
