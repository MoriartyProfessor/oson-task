#ifndef MINI_WALLET_TEST_DB_HPP
#define MINI_WALLET_TEST_DB_HPP

#include <gtest/gtest.h>
#include <libpq-fe.h>

#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

namespace mini_wallet::test {

inline constexpr const char *kUnreachableDb =
    "postgresql://nobody@127.0.0.1:1/none?connect_timeout=1";

inline std::string testDbUrl() {
    const char *url = std::getenv("MINI_WALLET_TEST_DB_URL");
    return url ? url : "";
}

class DbTest : public ::testing::Test {
  protected:
    void SetUp() override {
        url_ = testDbUrl();
        if (url_.empty())
            GTEST_SKIP() << "MINI_WALLET_TEST_DB_URL is not set";
    }

    const std::string &url() const { return url_; }

    void resetSchema() {
        std::ifstream file(MINI_WALLET_SCHEMA_PATH);
        std::stringstream schema;
        schema << file.rdbuf();

        std::unique_ptr<PGconn, decltype(&PQfinish)> conn(
            PQconnectdb(url_.c_str()), &PQfinish);
        ASSERT_EQ(PQstatus(conn.get()), CONNECTION_OK);
        for (const auto &sql :
             {std::string("SET client_min_messages = warning;"
                          "DROP TABLE IF EXISTS history_book, transfers, wallets"),
              schema.str()}) {
            std::unique_ptr<PGresult, decltype(&PQclear)> res(
                PQexec(conn.get(), sql.c_str()), &PQclear);
            ASSERT_EQ(PQresultStatus(res.get()), PGRES_COMMAND_OK)
                << PQerrorMessage(conn.get());
        }
    }

  private:
    std::string url_;
};

} // namespace mini_wallet::test

#endif
