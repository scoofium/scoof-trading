#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "sim/data/DataSource.h"

namespace scoof::sim {
    // Items held in memory, put in time order, those of one time in the order given, each given
    // once. Of the thread that runs the backtest, which reads it.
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
            return std::move(_items[_next++]); // given once: what is left of it is never read
        }

    private:
        std::vector<Data> _items;
        std::size_t _next = 0;
    };
}
