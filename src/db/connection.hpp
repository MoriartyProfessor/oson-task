#ifndef MINI_WALLET_DB_CONNECTION_HPP
#define MINI_WALLET_DB_CONNECTION_HPP

#include <libpq-fe.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace mini_wallet::db {

class DbError : public std::runtime_error {
  public:
    DbError(const std::string &message, std::string sqlState = {});

    const std::string &sqlState() const noexcept { return sqlState_; }

  private:
    std::string sqlState_;
};

class Result {
  public:
    explicit Result(PGresult *res) noexcept;

    int rows() const noexcept;
    bool isNull(int row, int col) const noexcept;
    std::string_view value(int row, int col) const noexcept;
    long affectedRows() const;

  private:
    std::unique_ptr<PGresult, decltype(&PQclear)> res_;
};

class Connection {
  public:
    explicit Connection(const std::string &conninfo);

    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;
    Connection(Connection &&) noexcept = default;
    Connection &operator=(Connection &&) noexcept = default;

    Result exec(const char *sql, const std::vector<std::string> &params = {});

    bool healthy() const noexcept;
    bool idle() const noexcept;
    bool reset() noexcept;

  private:
    std::unique_ptr<PGconn, decltype(&PQfinish)> conn_;
};

} // namespace mini_wallet::db

#endif
