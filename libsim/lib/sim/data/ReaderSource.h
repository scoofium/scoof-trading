#pragma once

#include <concepts>
#include <optional>
#include <utility>
#include <variant>

#include "sim/data/DataSource.h"

namespace scoof::sim {
    // A reader whose next() gives items of one market data type, in time order, and nothing
    // once there is none: libstore's, of files, for one.
    template<typename R, typename... Ts>
    concept ItemReader = requires(R& reader) {
        { *reader.next() } -> std::convertible_to<std::variant<Ts...>>;
    };

    // Items as a reader reads them. A reader that can fail keeps why; reader() reaches it after
    // the backtest, which ends for this source where its reader stopped. Of the thread that runs
    // the backtest, which reads it.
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
