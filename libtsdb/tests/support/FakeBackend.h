#pragma once

// A database of no kind, for tests of what is libtsdb's own: its tables made, or refused, as the
// test says, by a TableMaker that keeps what it was asked; its lines sent as the ILP client's
// defaults say, to a server such as QuestDbTestServer.

#include <expected>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "connect/io/IOContext.h"
#include "tsdb/backend/TableError.h"
#include "tsdb/backend/TableMaker.h"
#include "tsdb/backend/TsdbBackend.h"
#include "tsdb/table/TableSchema.h"

namespace scoof::tsdb::test {
    // What the fake's makers share with the test: of the home loop's thread.
    struct FakeTables final {
        // Each table asked for, in order, every time it was.
        std::vector<TableSchema> asked;
        bool refusing = false;
    };

    // Answers each table from the loop, never inside make(), as a maker must.
    class FakeTableMaker final: public TableMaker {
    public:
        FakeTableMaker(const io::IOContext& home, std::shared_ptr<FakeTables> tables):
            _home(home),
            _tables(std::move(tables)) {}

        ~FakeTableMaker() override {
            *_alive = false;
        }

        FakeTableMaker(const FakeTableMaker&) = delete;
        FakeTableMaker& operator=(const FakeTableMaker&) = delete;

        void make(const TableSchema& table, Done done) override {
            _tables->asked.push_back(table);
            _home.post([alive = _alive, refusing = _tables->refusing, done = std::move(done)]() mutable {
                if (!*alive) {
                    return; // destroyed: calls nothing back
                }
                if (refusing) {
                    return done(std::unexpected(TableError{.errc = TableErrc::refused, .detail = "no such thing"}));
                }
                done({});
            });
        }

    private:
        const io::IOContext& _home;
        std::shared_ptr<FakeTables> _tables;
        std::shared_ptr<bool> _alive = std::make_shared<bool>(true);
    };

    class FakeBackend final: public TsdbBackend {
    public:
        [[nodiscard]]
        ilp::IlpOptions ilp_options(ilp::IlpOptions given) const override {
            return given;
        }

        [[nodiscard]]
        std::expected<std::unique_ptr<TableMaker>, std::error_code> table_maker(const io::IOContext& home, const ilp::IlpEndpoint&,
                                                                                const ilp::IlpOptions&) const override {
            return std::make_unique<FakeTableMaker>(home, tables);
        }

        std::shared_ptr<FakeTables> tables = std::make_shared<FakeTables>();
    };
}
