#include "connect/redis/codec/details/TextValues.h"

#include <iterator>

#include "model/book/BookAction.h"
#include "model/book/BookSide.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"

namespace scoof::redis::details {
    namespace {
        // Up to four parts of a delta, split at ','; nothing for more.
        struct DeltaParts final {
            std::array<std::string_view, 4> parts{};
            std::size_t count = 0;
        };

        std::optional<DeltaParts> split_delta(std::string_view text) noexcept {
            DeltaParts out;
            while (true) {
                if (out.count == out.parts.size()) {
                    return std::nullopt;
                }
                const auto comma = text.find(',');
                out.parts[out.count++] = text.substr(0, comma);
                if (comma == std::string_view::npos) {
                    return out;
                }
                text.remove_prefix(comma + 1);
            }
        }

        constexpr std::array SIDES{BookSide::Bid, BookSide::Ask};
        constexpr std::array ACTIONS{BookAction::Add, BookAction::Update, BookAction::Delete, BookAction::Clear};
    }

    // The model's names of sides and actions are the stream's too.
    std::string item_text(const OrderBookDelta& delta) {
        switch (delta.action()) {
            case BookAction::Add:
            case BookAction::Update:
                return std::format("{},{},{},{}", to_string(delta.action()), to_string(delta.side()), delta.price(), delta.size());
            case BookAction::Delete:
                return std::format("{},{},{}", to_string(delta.action()), to_string(delta.side()), delta.price());
            case BookAction::Clear:
                break;
        }
        return std::string(to_string(BookAction::Clear));
    }

    std::string item_text(const Commission& commission) {
        return std::format("{}={}", commission.currency.symbol(), commission.amount);
    }

    std::optional<OrderBookDelta> delta_of(const std::string_view text) noexcept {
        const auto split = split_delta(text);
        if (!split) {
            return std::nullopt;
        }
        const auto& [parts, count] = *split;
        const auto action = enum_of(parts[0], ACTIONS);
        if (!action) {
            return std::nullopt;
        }
        if (*action == BookAction::Clear) {
            return count == 1 ? std::optional(OrderBookDelta::clear()) : std::nullopt;
        }

        const auto side = count >= 3 ? enum_of(parts[1], SIDES) : std::nullopt;
        const auto price = count >= 3 ? decimal_of<Price>(parts[2]) : std::nullopt;
        if (!side || !price) {
            return std::nullopt;
        }
        if (*action == BookAction::Delete) {
            return count == 3 ? std::optional(OrderBookDelta::remove(*side, *price)) : std::nullopt;
        }

        const auto size = count == 4 ? decimal_of<Quantity>(parts[3]) : std::nullopt;
        if (!size) {
            return std::nullopt;
        }
        return *action == BookAction::Add ? OrderBookDelta::add(*side, *price, *size) : OrderBookDelta::update(*side, *price, *size);
    }
}
