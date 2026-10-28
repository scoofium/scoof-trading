#include "protocol/redis/Decoders.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "model/book/BookAction.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "protocol/redis/details/TextValues.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::redis::details {
    namespace {
        using protocol::ParseErrc;
        using protocol::ParseError;

        // Reads fields one after another and keeps the first error, so that a decoder reads all
        // it needs and checks once: after the first failure, nothing more is read.
        class FieldReader final {
        public:
            // The value of the field `name`, which the entry must have, read by `read`, which
            // gives nothing for text it does not take.
            template<typename Read>
            auto get(const std::optional<std::string_view>& value, const std::string_view name, Read read) -> decltype(read(std::string_view{})) {
                if (_error) {
                    return std::nullopt;
                }
                if (!value) {
                    _error = ParseError{.errc = ParseErrc::missing_field, .field = name};
                    return std::nullopt;
                }
                auto out = read(*value);
                if (!out) {
                    _error = ParseError{.errc = ParseErrc::invalid_field, .field = name};
                }
                return out;
            }

            // Fails with invalid_field for `name`, unless something failed before.
            void invalid(const std::string_view name) {
                if (!_error) {
                    _error = ParseError{.errc = ParseErrc::invalid_field, .field = name};
                }
            }

            [[nodiscard]]
            const std::optional<ParseError>& error() const noexcept {
                return _error;
            }

        private:
            std::optional<ParseError> _error;
        };

        // Times and decimals as TextValues.h reads them, for FieldReader::get().
        constexpr auto time_of = value_of<std::chrono::milliseconds>;
        constexpr auto instrument_of = value_of<InstrumentId>;
        constexpr auto price_of = value_of<Price<>>;
        constexpr auto quantity_of = value_of<Quantity<>>;

        [[nodiscard]]
        std::optional<FixedPrecision> precision_of(const std::string_view text) noexcept {
            const auto precision = integer_of<FixedPrecision>(text);
            if (!precision || *precision >= DYNAMIC_PRECISION) {
                return std::nullopt;
            }
            return precision;
        }

        [[nodiscard]]
        std::optional<bool> flag_of(const std::string_view text) noexcept {
            if (text == "1") {
                return true;
            }
            if (text == "0") {
                return false;
            }
            return std::nullopt;
        }

        [[nodiscard]]
        std::optional<BookSide> side_of(const std::string_view text) noexcept {
            return enum_of(text, std::array{BookSide::Bid, BookSide::Ask});
        }

        [[nodiscard]]
        std::optional<BookAction> action_of(const std::string_view text) noexcept {
            return enum_of(text, std::array{BookAction::Add, BookAction::Update, BookAction::Delete, BookAction::Clear});
        }

        // Up to four parts of a delta, split at ','; nothing for more.
        struct DeltaParts final {
            std::array<std::string_view, 4> parts{};
            std::size_t count = 0;
        };

        [[nodiscard]]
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

        [[nodiscard]]
        std::optional<OrderBookDelta> delta_of(const std::string_view text) noexcept {
            const auto split = split_delta(text);
            if (!split) {
                return std::nullopt;
            }
            const auto& [parts, count] = *split;
            const auto action = action_of(parts[0]);
            if (!action) {
                return std::nullopt;
            }
            if (*action == BookAction::Clear) {
                return count == 1 ? std::optional(OrderBookDelta::clear()) : std::nullopt;
            }

            const auto side = count >= 3 ? side_of(parts[1]) : std::nullopt;
            const auto price = count >= 3 ? price_of(parts[2]) : std::nullopt;
            if (!side || !price) {
                return std::nullopt;
            }
            if (*action == BookAction::Delete) {
                return count == 3 ? std::optional(OrderBookDelta::remove(*side, *price)) : std::nullopt;
            }

            const auto size = count == 4 ? quantity_of(parts[3]) : std::nullopt;
            if (!size) {
                return std::nullopt;
            }
            return *action == BookAction::Add ? OrderBookDelta::add(*side, *price, *size) : OrderBookDelta::update(*side, *price, *size);
        }

        // The deltas joined by ';'; none for "".
        [[nodiscard]]
        std::optional<std::vector<OrderBookDelta>> deltas_of(std::string_view text) {
            std::vector<OrderBookDelta> deltas;
            if (text.empty()) {
                return deltas;
            }
            deltas.reserve(static_cast<std::size_t>(std::ranges::count(text, ';')) + 1);
            while (true) {
                const auto semicolon = text.find(';');
                const auto delta = delta_of(text.substr(0, semicolon));
                if (!delta) {
                    return std::nullopt;
                }
                deltas.push_back(*delta);
                if (semicolon == std::string_view::npos) {
                    return deltas;
                }
                text.remove_prefix(semicolon + 1);
            }
        }
    }

    std::expected<Bar, ParseError> decode_bar(const Found<BAR_FIELDS.size()>& found, const BarType& bar_type) {
        const auto& [type, open, high, low, close, volume, ts_event, ts_init] = found;
        FieldReader reader;
        const auto written = reader.get(type, BAR_TYPE, [](const std::string_view text) { return BarType::from(text); });
        if (written && *written != bar_type) {
            reader.invalid(BAR_TYPE);
        }
        const auto first = reader.get(open, OPEN, price_of);
        const auto highest = reader.get(high, HIGH, price_of);
        const auto lowest = reader.get(low, LOW, price_of);
        const auto last = reader.get(close, CLOSE, price_of);
        const auto traded = reader.get(volume, VOLUME, quantity_of);
        const auto event = reader.get(ts_event, TS_EVENT, time_of);
        const auto init = reader.get(ts_init, TS_INIT, time_of);
        if (reader.error()) {
            return std::unexpected(*reader.error());
        }

        // Bar::from() refuses prices of different precisions too, but this names the one at fault.
        for (const auto& [price, name]: {std::pair{*highest, HIGH}, std::pair{*lowest, LOW}, std::pair{*last, CLOSE}}) {
            if (price.precision() != first->precision()) {
                return std::unexpected(ParseError{.errc = ParseErrc::invalid_field, .field = name});
            }
        }
        const auto bar = Bar::from(bar_type, *first, *highest, *lowest, *last, *traded, *event, *init);
        if (!bar) {
            return std::unexpected(ParseError{.errc = ParseErrc::invalid_field, .field = HIGH}); // the high and low do not bound the others
        }
        return *bar;
    }

    std::expected<OrderBookDeltas, ParseError> decode_book(const Found<BOOK_FIELDS.size()>& found) {
        const auto& [instrument, snapshot, sequence, price_precision, size_precision, deltas, ts_event, ts_init] = found;
        FieldReader reader;
        const auto id = reader.get(instrument, INSTRUMENT, instrument_of);
        const auto is_snapshot = reader.get(snapshot, SNAPSHOT, flag_of);
        const auto number = reader.get(sequence, SEQUENCE, integer_of<std::uint64_t>);
        const auto prices = reader.get(price_precision, PRICE_PRECISION, precision_of);
        const auto sizes = reader.get(size_precision, SIZE_PRECISION, precision_of);
        auto changes = reader.get(deltas, DELTAS, deltas_of);
        const auto event = reader.get(ts_event, TS_EVENT, time_of);
        const auto init = reader.get(ts_init, TS_INIT, time_of);
        if (reader.error()) {
            return std::unexpected(*reader.error());
        }

        auto book = OrderBookDeltas::from(*id, *prices, *sizes, std::move(*changes), *is_snapshot, *number, *event, *init);
        if (!book) {
            return std::unexpected(ParseError{.errc = ParseErrc::invalid_field, .field = DELTAS}); // a level not at the book's precisions
        }
        return std::move(*book);
    }
}
