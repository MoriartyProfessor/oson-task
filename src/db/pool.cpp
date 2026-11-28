#include "pool.hpp"

#include <spdlog/spdlog.h>

#include <utility>

namespace mini_wallet::db {

ConnectionPool::Lease::Lease(ConnectionPool &pool,
                             std::unique_ptr<Connection> conn) noexcept
    : pool_(&pool), conn_(std::move(conn)) {}

ConnectionPool::Lease::Lease(Lease &&other) noexcept
    : pool_(other.pool_), conn_(std::move(other.conn_)) {}

ConnectionPool::Lease::~Lease() {
    if (conn_)
        pool_->release(std::move(conn_));
}

ConnectionPool::ConnectionPool(const std::string &conninfo, std::size_t size,
                               std::chrono::milliseconds acquireTimeout)
    : acquireTimeout_(acquireTimeout) {
    if (size == 0)
        throw std::invalid_argument("pool size must be positive");

    idle_.reserve(size);
    for (std::size_t i = 0; i < size; ++i)
        idle_.push_back(std::make_unique<Connection>(conninfo));

    spdlog::info("Database pool ready: {} connections", size);
}

ConnectionPool::Lease ConnectionPool::acquire() {
    std::unique_ptr<Connection> conn;
    {
        std::unique_lock lock(mutex_);
        if (!available_.wait_for(lock, acquireTimeout_,
                                 [this] { return !idle_.empty(); }))
            throw PoolTimeout();
        conn = std::move(idle_.back());
        idle_.pop_back();
    }

    if (!conn->healthy() && !conn->reset()) {
        release(std::move(conn));
        throw DbError("database connection lost and reconnect failed");
    }
    return Lease(*this, std::move(conn));
}

void ConnectionPool::release(std::unique_ptr<Connection> conn) noexcept {
    if (conn->healthy() && !conn->idle()) {
        spdlog::warn("Connection returned mid-transaction, resetting");
        conn->reset();
    }

    {
        std::lock_guard lock(mutex_);
        idle_.push_back(std::move(conn));
    }
    available_.notify_one();
}

} // namespace mini_wallet::db
