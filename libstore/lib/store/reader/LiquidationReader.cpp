#include "store/reader/LiquidationReader.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <string_view>
#include <utility>

#include "model/position/PositionSide.h"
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

        struct LiquidationLayout final {
            ColumnList list;
            CommonColumns common;
            std::size_t side = ColumnList::NONE;
            std::size_t price = ColumnList::NONE;
            std::size_t size = ColumnList::NONE;

            explicit LiquidationLayout(const LiquidationColumns& columns):
                common(CommonColumns::add_to(list, columns.instrument, columns.time)),
                side(list.add(columns.side, ColumnKind::text)),
                price(list.add(columns.price, ColumnKind::decimal)),
                size(list.add(columns.size, ColumnKind::decimal)) {}
        };

        // The side as ParquetWriter writes it, the model's name; nothing for any other.
        [[nodiscard]]
        std::optional<PositionSide> side_of(const std::string_view text) noexcept {
            for (const PositionSide side: {PositionSide::Long, PositionSide::Short}) {
                if (text == to_string(side)) {
                    return side;
                }
            }
            return std::nullopt;
        }
    }

    std::expected<LiquidationReader, StoreError> LiquidationReader::open(const std::filesystem::path& path, const LiquidationColumns& columns) {
        LiquidationLayout layout(columns);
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
        };
        return LiquidationReader(std::move(*rows), columns, at);
    }

    LiquidationReader::LiquidationReader(std::unique_ptr<details::ParquetRows> rows, const LiquidationColumns& columns, const Positions at):
        _rows(std::move(rows)),
        _at(at),
        _columns(columns) {}

    LiquidationReader::LiquidationReader(LiquidationReader&&) noexcept = default;
    LiquidationReader& LiquidationReader::operator=(LiquidationReader&&) noexcept = default;
    LiquidationReader::~LiquidationReader() = default;

    std::optional<Liquidation> LiquidationReader::next() {
        if (!_read) {
            read_all();
        }
        if (_error || _next == _sorted.size()) {
            return std::nullopt;
        }
        ++_count;
        return _sorted[_next++];
    }

    void LiquidationReader::read_all() {
        _read = true;
        while (auto row = read_row()) {
            _sorted.push_back(std::move(*row));
        }
        if (_error) {
            _sorted.clear();
            return;
        }
        std::ranges::stable_sort(_sorted, {}, &Liquidation::ts_venue);
    }

    std::optional<Liquidation> LiquidationReader::read_row() {
        if (_error || !_rows) {
            return std::nullopt;
        }
        auto fail = [this](StoreError error) -> std::optional<Liquidation> {
            _error = std::move(error);
            return std::nullopt;
        };

        const auto more = _rows->advance();
        if (!more) {
            return fail(more.error());
        }
        if (!*more) {
            _rows.reset();
            return std::nullopt;
        }

        const CommonColumns common{.ts_venue = _at.ts_venue, .ts_local = _at.ts_local, .instrument = _at.instrument};
        // Any time after any other: the rows are put in order once read.
        const auto head = details::RowHead::read(*_rows, common, _columns.instrument, _columns.time, std::chrono::milliseconds::min());
        if (!head) {
            return fail(head.error());
        }
        const auto text = _rows->text(_at.side);
        if (!text) {
            return fail(text.error());
        }
        const auto side = side_of(*text);
        if (!side) {
            return fail(_rows->error_at(_at.side, StoreErrc::invalid_value, std::format("'{}' is not long or short", *text)));
        }
        const auto price = details::fixed_at<Price>(*_rows, _at.price, _columns.price_precision);
        if (!price) {
            return fail(price.error());
        }
        const auto size = details::fixed_at<Quantity>(*_rows, _at.size, _columns.size_precision);
        if (!size) {
            return fail(size.error());
        }
        auto liquidation = Liquidation::from(head->instrument, *side, *price, *size, head->ts_venue, head->ts_local);
        if (!liquidation) {
            return fail(_rows->error_at(_at.size, StoreErrc::invalid_value, "a liquidation of nothing"));
        }

        return liquidation;
    }
}
