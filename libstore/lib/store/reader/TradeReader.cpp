#include "store/reader/TradeReader.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>
#include <utility>

#include "store/details/ColumnList.h"
#include "store/details/CommonColumns.h"
#include "store/details/Fields.h"
#include "store/details/ParquetRows.h"
#include "store/details/RowHead.h"

namespace scoof::store {
    namespace {
        using details::ColumnKind;
        using details::ColumnList;
        using details::CommonColumns;

        struct TradeLayout final {
            ColumnList list;
            CommonColumns common;
            std::size_t price = ColumnList::NONE;
            std::size_t size = ColumnList::NONE;
            std::size_t aggressor = ColumnList::NONE;
            std::size_t buyer_maker = ColumnList::NONE;
            std::size_t trade_id = ColumnList::NONE;

            explicit TradeLayout(const TradeColumns& columns):
                common(CommonColumns::add_to(list, columns.instrument, columns.time)),
                price(list.add(columns.price, ColumnKind::decimal)),
                size(list.add(columns.size, ColumnKind::decimal)),
                // One or the other: a file of buyer_maker flags has no side column, as a rule.
                aggressor(columns.buyer_maker ? ColumnList::NONE : list.add(columns.aggressor, ColumnKind::text)),
                buyer_maker(list.add(columns.buyer_maker, ColumnKind::flag)),
                trade_id(list.add(columns.trade_id, ColumnKind::text)) {}
        };

        bool equals_ignoring_case(const std::string_view a, const std::string_view b) noexcept {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const char x, const char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            });
        }

        [[nodiscard]]
        std::optional<AggressorSide> aggressor_of(const std::string_view text) noexcept {
            if (text.empty()) {
                return AggressorSide::NoAggressor;
            }
            if (equals_ignoring_case(text, "buy") || equals_ignoring_case(text, "b") || equals_ignoring_case(text, to_string(AggressorSide::Buyer))) {
                return AggressorSide::Buyer;
            }
            if (equals_ignoring_case(text, "sell") || equals_ignoring_case(text, "s") || equals_ignoring_case(text, to_string(AggressorSide::Seller))) {
                return AggressorSide::Seller;
            }
            // As ParquetWriter writes a trade without one, the model's name of it.
            if (equals_ignoring_case(text, to_string(AggressorSide::NoAggressor))) {
                return AggressorSide::NoAggressor;
            }
            return std::nullopt;
        }
    }

    std::expected<TradeReader, StoreError> TradeReader::open(const std::filesystem::path& path, const TradeColumns& columns) {
        TradeLayout layout(columns);
        auto rows = details::ParquetRows::open(path, std::move(layout.list.names), layout.list.kinds);
        if (!rows) {
            return std::unexpected(std::move(rows.error()));
        }
        const Positions at{
            .ts_venue = layout.common.ts_venue,
            .ts_local = layout.common.ts_local,
            .instrument = layout.common.instrument,
            .price = layout.price,
            .size = layout.size,
            .aggressor = layout.aggressor,
            .buyer_maker = layout.buyer_maker,
            .trade_id = layout.trade_id,
        };
        return TradeReader(std::move(*rows), columns, at);
    }

    TradeReader::TradeReader(std::unique_ptr<details::ParquetRows> rows, const TradeColumns& columns, const Positions at):
        _rows(std::move(rows)),
        _at(at),
        _columns(columns) {}

    TradeReader::TradeReader(TradeReader&&) noexcept = default;
    TradeReader& TradeReader::operator=(TradeReader&&) noexcept = default;
    TradeReader::~TradeReader() = default;

    std::optional<TradeTick> TradeReader::next() {
        if (_error || !_rows) {
            return std::nullopt;
        }
        auto fail = [this](StoreError error) -> std::optional<TradeTick> {
            _error = std::move(error);
            return std::nullopt;
        };

        while (true) {
            const auto more = _rows->advance();
            if (!more) {
                return fail(more.error());
            }
            if (!*more) {
                _rows.reset();
                return std::nullopt;
            }

            const CommonColumns common{.ts_venue = _at.ts_venue, .ts_local = _at.ts_local, .instrument = _at.instrument};
            const auto head = details::RowHead::read(*_rows, common, _columns.instrument, _columns.time, _last_event);
            if (!head) {
                return fail(head.error());
            }
            const auto price = details::fixed_at<Price>(*_rows, _at.price, _columns.price_precision);
            if (!price) {
                return fail(price.error());
            }
            const auto size = details::fixed_at<Quantity>(*_rows, _at.size, _columns.size_precision);
            if (!size) {
                return fail(size.error());
            }
            if (size->raw() == 0) {
                // A trade of nothing is none: what a venue's stream puts where a trade it does
                // not tell of took an id, as Binance's does. Its time still orders the rows.
                _last_event = head->ts_venue.since_epoch();
                ++_skipped;
                continue;
            }

            AggressorSide aggressor = AggressorSide::NoAggressor;
            if (_at.aggressor != ColumnList::NONE && !_rows->is_null(_at.aggressor)) {
                const auto text = _rows->text(_at.aggressor);
                if (!text) {
                    return fail(text.error());
                }
                const auto side = aggressor_of(*text);
                if (!side) {
                    return fail(_rows->error_at(_at.aggressor, StoreErrc::invalid_value, std::format("'{}' is not buy or sell", *text)));
                }
                aggressor = *side;
            } else if (_at.buyer_maker != ColumnList::NONE && !_rows->is_null(_at.buyer_maker)) {
                const auto buyer_maker = _rows->flag(_at.buyer_maker);
                if (!buyer_maker) {
                    return fail(buyer_maker.error());
                }
                aggressor = *buyer_maker ? AggressorSide::Seller : AggressorSide::Buyer;
            }

            const auto trade_id = _rows->text(_at.trade_id);
            if (!trade_id) {
                return fail(trade_id.error());
            }
            auto trade = TradeTick::from(head->instrument, *price, *size, aggressor, *trade_id, head->ts_venue, head->ts_local);
            if (!trade) {
                return fail(_rows->error_at(_at.trade_id, StoreErrc::invalid_value, std::format("'{}' is empty or longer than {}", *trade_id, TradeTick::MAX_TRADE_ID_LEN)));
            }

            _last_event = head->ts_venue.since_epoch();
            ++_count;
            return trade;
        }
    }
}
