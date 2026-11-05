#include "store/reader/BookReader.h"

#include <cctype>
#include <charconv>
#include <format>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "model/book/BookSide.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "store/details/ColumnKind.h"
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

        struct BookLayout final {
            ColumnList list;
            CommonColumns common;
            std::size_t side = ColumnList::NONE;
            std::size_t price = ColumnList::NONE;
            std::size_t size = ColumnList::NONE;
            std::size_t kind = ColumnList::NONE;
            std::size_t sequence = ColumnList::NONE;

            explicit BookLayout(const BookColumns& columns):
                common(CommonColumns::add_to(list, columns.instrument, columns.time)),
                side(list.add(columns.side, ColumnKind::text)),
                price(list.add(columns.price, ColumnKind::decimal)),
                size(list.add(columns.size, ColumnKind::decimal)),
                kind(list.add(columns.kind, ColumnKind::text)),
                sequence(list.add(columns.sequence, ColumnKind::text)) {}
        };

        // "bid", "buy" or "b" for the bids, "ask", "sell", "a" or "s" for the asks, in any case.
        std::optional<BookSide> side_of(const std::string_view text) noexcept {
            if (text.empty()) {
                return std::nullopt;
            }
            const auto lower = [](const char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
            const auto is = [&](const std::string_view word) {
                if (text.size() != 1 && text.size() != word.size()) {
                    return false;
                }
                for (std::size_t i = 0; i < text.size(); ++i) {
                    if (lower(text[i]) != word[i]) {
                        return false;
                    }
                }
                return true;
            };
            if (is("bid") || is("buy")) {
                return BookSide::Bid;
            }
            if (is("ask") || is("sell")) {
                return BookSide::Ask;
            }
            return std::nullopt;
        }
    }

    bool BookReader::Row::with(const Row& other, const bool by_sequence) const noexcept {
        if (instrument != other.instrument || snapshot != other.snapshot) {
            return false;
        }
        return by_sequence ? sequence == other.sequence : ts_venue == other.ts_venue;
    }

    std::expected<BookReader, StoreError> BookReader::open(const std::filesystem::path& path, const BookColumns& columns) {
        BookLayout layout(columns);
        auto rows = details::ParquetRows::open(path, std::move(layout.list.names), layout.list.kinds);
        if (!rows) {
            return std::unexpected(std::move(rows.error()));
        }
        const Positions at{
            .ts_venue = layout.common.ts_venue,
            .ts_local = layout.common.ts_local,
            .instrument = layout.common.instrument,
            .side = layout.side,
            .price = layout.price,
            .size = layout.size,
            .kind = layout.kind,
            .sequence = layout.sequence,
        };
        return BookReader(std::move(*rows), columns, at);
    }

    BookReader::BookReader(std::unique_ptr<details::ParquetRows> rows, const BookColumns& columns, const Positions at):
        _rows(std::move(rows)),
        _at(at),
        _columns(columns) {}

    BookReader::BookReader(BookReader&&) noexcept = default;
    BookReader& BookReader::operator=(BookReader&&) noexcept = default;
    BookReader::~BookReader() = default;

    std::expected<std::optional<BookReader::Row>, StoreError> BookReader::read_row() {
        if (!_rows) {
            return std::nullopt;
        }
        const auto more = _rows->advance();
        if (!more) {
            return std::unexpected(more.error());
        }
        if (!*more) {
            _rows.reset();
            return std::nullopt;
        }

        const CommonColumns common{.ts_venue = _at.ts_venue, .ts_local = _at.ts_local, .instrument = _at.instrument};
        const auto head = details::RowHead::read(*_rows, common, _columns.instrument, _columns.time, _last_event);
        if (!head) {
            return std::unexpected(head.error());
        }
        const auto side_text = _rows->text(_at.side);
        if (!side_text) {
            return std::unexpected(side_text.error());
        }
        const auto side = side_of(*side_text);
        if (!side) {
            return std::unexpected(_rows->error_at(_at.side, StoreErrc::invalid_value, std::format("'{}' is not a side", *side_text)));
        }
        const auto price = details::fixed_at<Price<>>(*_rows, _at.price, _columns.price_precision);
        if (!price) {
            return std::unexpected(price.error());
        }
        const auto size = details::fixed_at<Quantity<>>(*_rows, _at.size, _columns.size_precision);
        if (!size) {
            return std::unexpected(size.error());
        }
        bool snapshot = false;
        if (_at.kind != ColumnList::NONE) {
            const auto kind = _rows->text(_at.kind);
            if (!kind) {
                return std::unexpected(kind.error());
            }
            snapshot = *kind == _columns.snapshot_kind;
        }
        std::uint64_t sequence = 0;
        if (_at.sequence != ColumnList::NONE) {
            const auto digits = _rows->text(_at.sequence);
            if (!digits) {
                return std::unexpected(digits.error());
            }
            const auto [end, parsed] = std::from_chars(digits->data(), digits->data() + digits->size(), sequence);
            if (parsed != std::errc{} || end != digits->data() + digits->size()) {
                return std::unexpected(_rows->error_at(_at.sequence, StoreErrc::invalid_value, std::format("'{}' is not an update's number", *digits)));
            }
        }
        _last_event = head->ts_venue.since_epoch();
        // A level of no size is one that went, which update() takes as well.
        return Row{.instrument = head->instrument,
                   .ts_venue = head->ts_venue,
                   .ts_local = head->ts_local,
                   .snapshot = snapshot,
                   .sequence = sequence,
                   .delta = OrderBookDelta::update(*side, *price, *size)};
    }

    std::optional<OrderBookDeltas> BookReader::next() {
        if (_error) {
            return std::nullopt;
        }
        auto fail = [this](StoreError error) -> std::optional<OrderBookDeltas> {
            _error = std::move(error);
            _pending.reset();
            return std::nullopt;
        };

        std::optional<Row> first = std::move(_pending);
        _pending.reset();
        if (!first) {
            auto row = read_row();
            if (!row) {
                return fail(std::move(row.error()));
            }
            if (!*row) {
                return std::nullopt;
            }
            first = std::move(**row);
        }

        // The rows that follow, up to the first of another update, which is kept for the next.
        const bool by_sequence = _at.sequence != ColumnList::NONE;
        std::vector<OrderBookDelta> deltas{first->delta};
        while (true) {
            auto row = read_row();
            if (!row) {
                return fail(std::move(row.error()));
            }
            if (!*row) {
                break;
            }
            if (!first->with(**row, by_sequence)) {
                _pending = std::move(**row);
                break;
            }
            deltas.push_back((*row)->delta);
        }

        auto update = OrderBookDeltas::from(first->instrument, _columns.price_precision, _columns.size_precision, std::move(deltas), first->snapshot, first->sequence,
                                            first->ts_venue, first->ts_local);
        if (!update) {
            return fail(StoreError{StoreErrc::invalid_value, std::format("update {}: a level is not at the precisions asked for", _count + 1)});
        }
        ++_count;
        return update;
    }
}
