// Tests for the QuestDB backend against a local server that answers as QuestDB does: the tables
// made through /exec, a statement each, with the credentials; what QuestDB says when it refuses
// one; where the ILP client is told to send; and a sink of it, end to end.

#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/TradeTick.h"
#include "output/report/RecordingReporter.h"
#include "tsdb/backend/TableError.h"
#include "tsdb/questdb/CreateTable.h"
#include "tsdb/questdb/ExecTableMaker.h"
#include "tsdb/questdb/QuestDb.h"
#include "tsdb/sink/TsdbSink.h"
#include "tsdb/table/TableSchemas.h"
#include "tsdb/table/TsdbTables.h"
#include "support/QuestDbTestServer.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using tsdb::TableError;
    using tsdb::TableErrc;
    using tsdb::questdb::ExecTableMaker;
    using tsdb::questdb::QuestDb;
    using tsdb::test::QuestDbTestServer;

    // What the maker answers of `table`, the loop run until it does.
    [[nodiscard]]
    std::expected<void, TableError> make(const io::IOContext& context, tsdb::TableMaker& maker, const tsdb::TableSchema& table) {
        std::optional<std::expected<void, TableError>> answer;
        maker.make(table, [&](std::expected<void, TableError> made) {
            answer = std::move(made);
            context.stop();
        });
        EXPECT_FALSE(answer); // from the loop, never from inside make()
        const auto stop = context.after(5s, [&] { context.stop(); });
        context.run();
        if (!answer) {
            ADD_FAILURE() << "no answer";
            return std::unexpected(TableError{});
        }
        return *answer;
    }

    ExecTableMaker maker_of(const io::IOContext& context, const QuestDbTestServer& server, std::string authorization = "") {
        auto client = https::HttpsClient::create(context, {.host = "localhost", .port = server.port()}, {.tls = false});
        if (!client) {
            throw std::system_error(client.error());
        }
        return ExecTableMaker(std::move(*client), std::move(authorization), {});
    }
}

TEST(ExecTableMakerTest, QueriesAreUrlEncoded) {
    EXPECT_EQ(tsdb::questdb::url_encoded(R"(CREATE TABLE "a b" (x LONG);)"), "CREATE%20TABLE%20%22a%20b%22%20%28x%20LONG%29%3B");
    EXPECT_EQ(tsdb::questdb::url_encoded("ok-_.~09AZaz"), "ok-_.~09AZaz");
    EXPECT_EQ(tsdb::questdb::url_encoded("ü"), "%C3%BC");
}

TEST(ExecTableMakerTest, MakesATableThroughExecWithTheCredentials) {
    const QuestDbTestServer server;
    const io::IOContext context;
    auto maker = maker_of(context, server, "Bearer secret");
    const auto trades = tsdb::table_schema<TradeTick>("demo_trades");
    ASSERT_TRUE(make(context, maker, trades));

    ASSERT_EQ(server.statements().size(), 1u);
    EXPECT_EQ(server.statements()[0], tsdb::questdb::url_encoded(tsdb::questdb::create_table(trades)));
    for (const auto& request: server.received()) {
        EXPECT_EQ(request.header("Authorization"), "Bearer secret");
    }
}

TEST(ExecTableMakerTest, ATableRefusedSaysWhatQuestDbSaid) {
    QuestDbTestServer server;
    server.refusing_exec = true;
    const io::IOContext context;
    auto maker = maker_of(context, server);
    const auto made = make(context, maker, tsdb::book_table_schema("books"));
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().errc, TableErrc::refused);
    EXPECT_EQ(made.error().detail, R"(400 {"error":"no"})");
}

TEST(ExecTableMakerTest, AServerNotThereIsUnreachable) {
    std::string port;
    {
        const QuestDbTestServer gone;
        port = gone.port();
    }
    const io::IOContext context;
    auto client = https::HttpsClient::create(context, {.host = "localhost", .port = port}, {.tls = false, .connect_timeout = 1s});
    ASSERT_TRUE(client);
    ExecTableMaker maker(std::move(*client), "", {});
    const auto made = make(context, maker, tsdb::book_table_schema("books"));
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().errc, TableErrc::unreachable);
}

TEST(ExecTableMakerTest, AServerThatClosesWithoutAnAnswerIsAskedOfItsPort) {
    // As QuestDB's port of ILP over TCP does with an HTTP request.
    const scoof::test::HttpTestServer server([](const scoof::test::HttpReceived&) -> scoof::test::HttpTestServer::Reply {
        return scoof::test::HttpTestServer::Drop{};
    });
    const io::IOContext context;
    auto client = https::HttpsClient::create(context, {.host = "localhost", .port = server.port()}, {.tls = false});
    ASSERT_TRUE(client);
    ExecTableMaker maker(std::move(*client), "", {});
    const auto made = make(context, maker, tsdb::book_table_schema("books"));
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().errc, TableErrc::unreachable);
    EXPECT_NE(made.error().detail.find("is it QuestDB's HTTP port (9000 by default)?"), std::string::npos) << made.error().detail;
}

TEST(QuestDbTest, TheClientWritesAndAsksWhereQuestDbSays) {
    const auto options = QuestDb().ilp_options({.write_target = "/elsewhere", .settings_target = "", .token = "t"});
    EXPECT_EQ(options.write_target, "/write?precision=n");
    EXPECT_EQ(options.settings_target, "/settings");
    EXPECT_EQ(options.token, "t"); // the program's own, kept
}

TEST(QuestDbTest, ASinkOfItMakesTheTablesThenWrites) {
    const QuestDbTestServer server;
    const io::IOContext context;
    output::RecordingReporter reporter;
    auto made = tsdb::TsdbSink::create(context, QuestDb(), {.host = "localhost", .port = server.port()}, {.retry_timeout = 0ms}, reporter);
    ASSERT_TRUE(made) << made.error().message();
    auto& sink = **made;
    sink.make_tables({tsdb::table_schema<TradeTick>("trades")});
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (!sink.ready() && std::chrono::steady_clock::now() < end) {
        if (context.poll() == 0) {
            std::this_thread::sleep_for(1ms);
        }
    }
    ASSERT_TRUE(sink.ready());
    const auto btc = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    sink.write("trades", *TradeTick::from(btc, Price(670000, 1), Quantity(1, 3), AggressorSide::Buyer, "t-1", 5ms, 6ms));
    ASSERT_TRUE(sink.flush_and_wait(5s));

    ASSERT_EQ(server.statements().size(), 1u);
    EXPECT_TRUE(server.statements()[0].starts_with("CREATE%20TABLE%20IF%20NOT%20EXISTS%20%22trades%22")) << server.statements()[0];
    EXPECT_TRUE(server.lines().starts_with("trades,instrument=BTCUSDT-LINEAR.BYBIT")) << server.lines();
    EXPECT_TRUE(reporter.lines(output::ReportLevel::error).empty());
}
