#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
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

    // A reader whose next() gives items of one market data type, in time order, and nothing
    // once there is none: libstore's, of files, for one.
    template<typename R, typename... Ts>
    concept ItemReader = requires(R& reader) {
        { *reader.next() } -> std::convertible_to<std::variant<Ts...>>;
    };

    // Items as a reader reads them. A reader that can fail keeps why; reader() reaches it after
    // the backtest, which ends for this source where its reader stopped.
    template<typename R, MarketData... Ts>
        requires ItemReader<R, Ts...>
    class ReaderSource final: public DataSource<Ts...> {
    public:
        using Data = std::variant<Ts...>;

        explicit ReaderSource(R reader):
            _reader(std::move(reader)) {}

        [[nodiscard]]
        std::optional<Data> next() override {
            auto item = _reader.next();
            if (!item) {
                return std::nullopt;
            }
            return Data(std::move(*item));
        }

        [[nodiscard]]
        const R& reader() const noexcept {
            return _reader;
        }

    private:
        R _reader;
    };
}
