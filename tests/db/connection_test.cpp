#include "db/connection.hpp"
#include "test_db.hpp"

#include <gtest/gtest.h>

#include <string>
#include <utility>

using mini_wallet::db::Connection;
using mini_wallet::db::DbError;
using mini_wallet::test::DbTest;
using mini_wallet::test::kUnreachableDb;

namespace {

std::string backendPid(Connection &conn) {
    return std::string(conn.exec("SELECT pg_backend_pid()").value(0, 0));
}

void terminate(const std::string &url, const std::string &pid) {
    Connection killer(url);
    killer.exec("SELECT pg_terminate_backend($1::int)", {pid});
}

} // namespace

TEST(ConnectionOffline, UnreachableServerThrows) {
    EXPECT_THROW(Connection{kUnreachableDb}, DbError);
}

class ConnectionTest : public DbTest {};

TEST_F(ConnectionTest, ConnectsAndSelects) {
    Connection conn(url());
    EXPECT_TRUE(conn.healthy());
    EXPECT_TRUE(conn.idle());

    const auto res = conn.exec("SELECT 1, 'two'");
    ASSERT_EQ(res.rows(), 1);
    EXPECT_EQ(res.value(0, 0), "1");
    EXPECT_EQ(res.value(0, 1), "two");
}

TEST_F(ConnectionTest, ParametersAreNotInterpolated) {
    Connection conn(url());
    const std::string hostile = "x'; DROP TABLE pg_class; --";
    const auto res = conn.exec("SELECT $1::text", {hostile});
    EXPECT_EQ(res.value(0, 0), hostile);
}

TEST_F(ConnectionTest, DistinguishesNullFromEmpty) {
    Connection conn(url());
    const auto res = conn.exec("SELECT NULL::text, ''::text");
    EXPECT_TRUE(res.isNull(0, 0));
    EXPECT_FALSE(res.isNull(0, 1));
    EXPECT_EQ(res.value(0, 0), "");
    EXPECT_EQ(res.value(0, 1), "");
}

TEST_F(ConnectionTest, ReportsAffectedRows) {
    Connection conn(url());
    conn.exec("CREATE TEMP TABLE t (v int)");
    EXPECT_EQ(conn.exec("INSERT INTO t VALUES (1), (2), (3)").affectedRows(), 3);
    EXPECT_EQ(conn.exec("UPDATE t SET v = v + 1 WHERE v > 1").affectedRows(), 2);
    EXPECT_EQ(conn.exec("SELECT 1").affectedRows(), 1);
    EXPECT_EQ(conn.exec("SET search_path TO public").affectedRows(), 0);
}

TEST_F(ConnectionTest, SqlErrorCarriesSqlState) {
    Connection conn(url());
    try {
        conn.exec("SELECT 1 / 0");
        FAIL() << "expected DbError";
    } catch (const DbError &e) {
        EXPECT_EQ(e.sqlState(), "22012");
        EXPECT_NE(std::string(e.what()).find("division by zero"),
                  std::string::npos);
    }
}

TEST_F(ConnectionTest, InvalidParameterCarriesSqlState) {
    Connection conn(url());
    try {
        conn.exec("SELECT $1::uuid", {"not-a-uuid"});
        FAIL() << "expected DbError";
    } catch (const DbError &e) {
        EXPECT_EQ(e.sqlState(), "22P02");
    }
}

TEST_F(ConnectionTest, RejectsMultipleStatements) {
    Connection conn(url());
    EXPECT_THROW(conn.exec("SELECT 1; SELECT 2"), DbError);
    EXPECT_TRUE(conn.healthy());
}

TEST_F(ConnectionTest, IdleTracksTransactionState) {
    Connection conn(url());
    conn.exec("BEGIN");
    EXPECT_FALSE(conn.idle());
    conn.exec("COMMIT");
    EXPECT_TRUE(conn.idle());

    conn.exec("BEGIN");
    EXPECT_THROW(conn.exec("SELECT 1 / 0"), DbError);
    EXPECT_FALSE(conn.idle());
    conn.exec("ROLLBACK");
    EXPECT_TRUE(conn.idle());
}

TEST_F(ConnectionTest, MoveTransfersOwnership) {
    Connection a(url());
    Connection b(std::move(a));
    EXPECT_FALSE(a.healthy());
    EXPECT_TRUE(b.healthy());
    EXPECT_EQ(b.exec("SELECT 1").value(0, 0), "1");
}

TEST_F(ConnectionTest, ResetRecoversTerminatedSession) {
    Connection conn(url());
    terminate(url(), backendPid(conn));

    EXPECT_THROW(conn.exec("SELECT 1"), DbError);
    EXPECT_FALSE(conn.healthy());

    EXPECT_TRUE(conn.reset());
    EXPECT_EQ(conn.exec("SELECT 1").value(0, 0), "1");
}
