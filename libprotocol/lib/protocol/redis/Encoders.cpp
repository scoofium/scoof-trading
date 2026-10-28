#include "protocol/redis/Encoders.h"

#include <chrono>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

#include "model/book/BookAction.h"
#include "model/book/BookSide.h"
#include "model/position/PositionSide.h"
#include "protocol/redis/details/Fields.h"

namespace scoof::redis {
    namespace {
        using namespace details;

        void field(std::vector<std::string>& out, const std::string_view name, std::string value) {
            out.emplace_back(name);
            out.push_back(std::move(value));
        }

        // Prices, sizes and rates, by Fixed's formatter: at their precision, trailing zeros and all.
        template<typename T>
        void decimal(std::vector<std::string>& out, const std::string_view name, const T value) {
            field(out, name, std::format("{}", value));
        }

        void times(std::vector<std::string>& out, const Message& message) {
            field(out, TS_EVENT, std::to_string(message.ts_event().count()));
            field(out, TS_INIT, std::to_string(message.ts_init().count()));
        }

        // The model's names of the aggressor, sides and actions are the stream's too.
        std::string deltas_text(const OrderBookDeltas& deltas) {
            std::string text;
            for (const OrderBookDelta& delta: deltas.deltas()) {
                if (!text.empty()) {
                    text.push_back(';');
                }
                const auto out = std::back_inserter(text);
                switch (delta.action()) {
                    case BookAction::Add:
                    case BookAction::Update:
                        std::format_to(out, "{},{},{},{}", to_string(delta.action()), to_string(delta.side()), delta.price(), delta.size());
                        break;
                    case BookAction::Delete:
                        std::format_to(out, "{},{},{}", to_string(delta.action()), to_string(delta.side()), delta.price());
                        break;
                    case BookAction::Clear:
                        text.append(to_string(delta.action()));
                        break;
                }
            }
            return text;
        }

        // Each currency's commissions as "<currency>=<amount>", joined by ';'.
        std::string commissions_text(const Position& position) {
            std::string text;
            for (const Commission& commission: position.commissions()) {
                if (!text.empty()) {
                    text.push_back(';');
                }
                std::format_to(std::back_inserter(text), "{}={}", commission.currency.symbol(), commission.amount);
            }
            return text;
        }

        // A decimal, or "" for none.
        template<typename T>
        std::string optional_text(const std::optional<T>& value) {
            return value ? std::format("{}", *value) : std::string();
        }
    }

    void encode(const Bar& bar, std::vector<std::string>& out) {
        field(out, BAR_TYPE, bar.bar_type().to_string());
        decimal(out, OPEN, bar.open());
        decimal(out, HIGH, bar.high());
        decimal(out, LOW, bar.low());
        decimal(out, CLOSE, bar.close());
        decimal(out, VOLUME, bar.volume());
        times(out, bar);
    }

    void encode(const OrderBookDeltas& deltas, std::vector<std::string>& out) {
        field(out, INSTRUMENT, std::string(deltas.instrument_id().value()));
        field(out, SNAPSHOT, deltas.is_snapshot() ? "1" : "0");
        field(out, SEQUENCE, std::to_string(deltas.sequence()));
        field(out, PRICE_PRECISION, std::to_string(deltas.price_precision()));
        field(out, SIZE_PRECISION, std::to_string(deltas.size_precision()));
        field(out, DELTAS, deltas_text(deltas));
        times(out, deltas);
    }

    void encode(const Position& position, const std::optional<Price<>> mark, std::vector<std::string>& out) {
        const auto unrealized = mark ? position.unrealized_pnl(*mark) : std::nullopt;
        field(out, INSTRUMENT, std::string(position.instrument_id().value()));
        field(out, SIDE, std::string(to_string(position.side())));
        decimal(out, QUANTITY, position.quantity());
        field(out, AVERAGE_PRICE, optional_text(position.average_open_price()));
        // A mark the position cannot be valued at is no mark of it.
        field(out, MARK, unrealized ? optional_text(mark) : std::string());
        decimal(out, REALIZED_PNL, position.realized_pnl());
        field(out, UNREALIZED_PNL, optional_text(unrealized));
        decimal(out, FUNDING, position.funding());
        field(out, COMMISSIONS, commissions_text(position));
        field(out, FILLS, std::to_string(position.fill_count()));
        field(out, TS_OPENED, std::to_string(position.ts_opened().count()));
        field(out, TS_LAST, std::to_string(position.ts_last().count()));
    }
}
