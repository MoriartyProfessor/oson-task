#ifndef MINI_WALLET_DB_POOL_HPP
#define MINI_WALLET_DB_POOL_HPP

#include "connection.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace mini_wallet::db {

class PoolTimeout : public std::runtime_error {
  public:
    PoolTimeout() : std::runtime_error("timed out waiting for a connection") {}
};

class ConnectionPool {
  public:
    class Lease {
      public:
        Lease(ConnectionPool &pool, std::unique_ptr<Connection> conn) noexcept;
        ~Lease();

        Lease(Lease &&other) noexcept;
        Lease(const Lease &) = delete;
        Lease &operator=(const Lease &) = delete;
        Lease &operator=(Lease &&) = delete;

        Connection &operator*() const noexcept { return *conn_; }
        Connection *operator->() const noexcept { return conn_.get(); }

      private:
        ConnectionPool *pool_;
        std::unique_ptr<Connection> conn_;
    };

    ConnectionPool(const std::string &conninfo, std::size_t size,
                   std::chrono::milliseconds acquireTimeout);

    ConnectionPool(const ConnectionPool &) = delete;
    ConnectionPool &operator=(const ConnectionPool &) = delete;

    Lease acquire();

  private:
    void release(std::unique_ptr<Connection> conn) noexcept;

    std::chrono::milliseconds acquireTimeout_;
    std::mutex mutex_;
    std::condition_variable available_;
    std::vector<std::unique_ptr<Connection>> idle_;
};

} // namespace mini_wallet::db

#endif
