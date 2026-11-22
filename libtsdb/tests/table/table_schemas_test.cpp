// Tests for the tables as data: each written field a column, of the type write_row() writes it
// as, in the order of the type's Schema, with its designated time and keys, as every backend
// makes them.

#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "model/order/event/OrderFilled.h"
#include "model/position/MarkedPosition.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tsdb/table/TableSchemas.h"
#include "tsdb/table/TsdbTables.h"

using scoof::MarkedPosition;
using scoof::OrderFilled;
using scoof::QuoteTick;
using scoof::TradeTick;
using scoof::tsdb::ColumnType;
using scoof::tsdb::TableColumn;
using scoof::tsdb::book_table_schema;
using scoof::tsdb::table_schema;

TEST(TableSchemasTest, TradesAreOfTheirFieldsWithTheirKeys) {
    const auto trades = table_schema<TradeTick>();
    EXPECT_EQ(trades.name, "trades");
    EXPECT_EQ(trades.columns, (std::vector<TableColumn>{{"instrument", ColumnType::symbol},
                                                        {"price", ColumnType::decimal},
                                                        {"size", ColumnType::decimal},
                                                        {"aggressor", ColumnType::symbol},
                                                        {"trade_id", ColumnType::text},
                                                        {"ts_venue", ColumnType::time},
                                                        {"ts_local", ColumnType::time}}));
    EXPECT_EQ(trades.designated, "ts_venue");
    EXPECT_EQ(trades.keys, (std::vector<std::string>{"instrument", "trade_id"}));
}

TEST(TableSchemasTest, ANameMayBeGivenAndQuotesHaveNoKeys) {
    const auto quotes = table_schema<QuoteTick>("demo_quotes");
    EXPECT_EQ(quotes.name, "demo_quotes");
    EXPECT_TRUE(quotes.keys.empty());
}

TEST(TableSchemasTest, TextItsTableNamesASymbolIsOne) {
    const auto fills = table_schema<OrderFilled>();
    EXPECT_NE(std::ranges::find(fills.columns, TableColumn{"commission_currency", ColumnType::symbol}), fills.columns.end());
    EXPECT_NE(std::ranges::find(fills.columns, TableColumn{"client_order_id", ColumnType::text}), fills.columns.end());
}

TEST(TableSchemasTest, FieldsItsTableOmitsAreNoColumns) {
    const auto positions = table_schema<MarkedPosition>();
    EXPECT_EQ(std::ranges::find(positions.columns, std::string("commissions"), &TableColumn::name), positions.columns.end());
    EXPECT_EQ(positions.designated, "ts_local");
    EXPECT_EQ(positions.keys, (std::vector<std::string>{"instrument"}));
}

TEST(TableSchemasTest, BooksAreTheirSidesAsArrays) {
    const auto books = book_table_schema("books");
    EXPECT_EQ(books.columns, (std::vector<TableColumn>{{"instrument", ColumnType::symbol},
                                                       {"bids", ColumnType::float64_array},
                                                       {"asks", ColumnType::float64_array},
                                                       {"sequence", ColumnType::integer},
                                                       {"ts_local", ColumnType::time},
                                                       {"ts_venue", ColumnType::time}}));
    EXPECT_EQ(books.designated, "ts_venue");
    EXPECT_TRUE(books.keys.empty());
}
