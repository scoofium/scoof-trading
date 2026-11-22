// Tests for QuestDB's CREATE TABLE statements, of the tables table_schema() describes: each
// column of the type that write_row() writes, of QuestDB's type for it, with the table's
// designated timestamp and keys.

#include <gtest/gtest.h>

#include "model/bar/Bar.h"
#include "model/order/Order.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/MarkedPosition.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tsdb/questdb/CreateTable.h"
#include "tsdb/table/TableSchemas.h"
#include "tsdb/table/TsdbTables.h"

using scoof::Bar;
using scoof::MarkedPosition;
using scoof::Order;
using scoof::OrderFilled;
using scoof::QuoteTick;
using scoof::TradeTick;
using scoof::tsdb::book_table_schema;
using scoof::tsdb::table_schema;
using scoof::tsdb::questdb::Partition;
using scoof::tsdb::questdb::create_table;

TEST(CreateTableTest, TradesAreKeptOnceByInstrumentAndTradeId) {
    EXPECT_EQ(create_table(table_schema<TradeTick>()),
              R"(CREATE TABLE IF NOT EXISTS "trades" ("instrument" SYMBOL, "price" DECIMAL(38, 18), "size" DECIMAL(38, 18), "aggressor" SYMBOL, )"
              R"("trade_id" VARCHAR, "ts_venue" TIMESTAMP, "ts_local" TIMESTAMP) TIMESTAMP("ts_venue") PARTITION BY DAY WAL )"
              R"(DEDUP UPSERT KEYS("ts_venue", "instrument", "trade_id");)");
}

TEST(CreateTableTest, QuotesHaveNoKeys) {
    EXPECT_EQ(create_table(table_schema<QuoteTick>()),
              R"(CREATE TABLE IF NOT EXISTS "quotes" ("instrument" SYMBOL, "bid" DECIMAL(38, 18), "ask" DECIMAL(38, 18), "bid_size" DECIMAL(38, 18), )"
              R"("ask_size" DECIMAL(38, 18), "ts_venue" TIMESTAMP, "ts_local" TIMESTAMP) TIMESTAMP("ts_venue") PARTITION BY DAY WAL;)");
}

TEST(CreateTableTest, TextATableNamesASymbolIsOne) {
    const auto sql = create_table(table_schema<OrderFilled>());
    EXPECT_NE(sql.find(R"("commission_currency" SYMBOL)"), std::string::npos) << sql;
    EXPECT_NE(sql.find(R"("client_order_id" VARCHAR)"), std::string::npos) << sql;
    EXPECT_NE(sql.find(R"("side" SYMBOL)"), std::string::npos) << sql;
}

TEST(CreateTableTest, OptionsAndANameMayBeGiven) {
    EXPECT_EQ(create_table(table_schema<Bar>("bars_1m"), {.decimal_precision = 18, .decimal_scale = 8, .partition = Partition::month, .dedup = false}),
              R"(CREATE TABLE IF NOT EXISTS "bars_1m" ("bar_type" SYMBOL, "open" DECIMAL(18, 8), "high" DECIMAL(18, 8), "low" DECIMAL(18, 8), )"
              R"("close" DECIMAL(18, 8), "volume" DECIMAL(18, 8), "ts_venue" TIMESTAMP, "ts_local" TIMESTAMP) TIMESTAMP("ts_venue") )"
              R"(PARTITION BY MONTH WAL;)");
}

TEST(CreateTableTest, BooksAreArraysOfDoubles) {
    EXPECT_EQ(create_table(book_table_schema("books")),
              R"(CREATE TABLE IF NOT EXISTS "books" ("instrument" SYMBOL, "bids" DOUBLE[][], "asks" DOUBLE[][], "sequence" LONG, )"
              R"("ts_local" TIMESTAMP, "ts_venue" TIMESTAMP) TIMESTAMP("ts_venue") PARTITION BY DAY WAL;)");
}

TEST(CreateTableTest, OrdersAreKeptOnceByIdAndEventCount) {
    const auto sql = create_table(table_schema<Order>());
    EXPECT_TRUE(sql.starts_with(R"(CREATE TABLE IF NOT EXISTS "orders" ("client_order_id" VARCHAR, "venue_order_id" VARCHAR, "instrument" SYMBOL, )")) << sql;
    EXPECT_NE(sql.find(R"("post_only" BOOLEAN)"), std::string::npos) << sql;
    EXPECT_NE(sql.find(R"("events" LONG)"), std::string::npos) << sql;
    EXPECT_TRUE(sql.ends_with(R"(TIMESTAMP("ts_last_local") PARTITION BY DAY WAL DEDUP UPSERT KEYS("ts_last_local", "client_order_id", "events");)")) << sql;
}

TEST(CreateTableTest, PositionsAreTimedWhenValued) {
    const auto sql = create_table(table_schema<MarkedPosition>());
    EXPECT_NE(sql.find(R"("fills" LONG)"), std::string::npos) << sql;
    EXPECT_NE(sql.find(R"("ts_opened" TIMESTAMP)"), std::string::npos) << sql;
    EXPECT_TRUE(sql.ends_with(R"(TIMESTAMP("ts_local") PARTITION BY DAY WAL DEDUP UPSERT KEYS("ts_local", "instrument");)")) << sql;
}
