#include "db/pool.hpp"
#include "test_db.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using mini_wallet::db::Connection;
using mini_wallet::db::ConnectionPool;
using mini_wallet::db::DbError;
using mini_wallet::db::PoolTimeout;
using mini_wallet::test::DbTest;
using mini_wallet::test::kUnreachableDb;
using namespace std::chrono_literals;

TEST(PoolOffline, ZeroSizeThrows) {
    EXPECT_THROW(ConnectionPool(kUnreachableDb, 0, 100ms),
                 std::invalid_argument);
}

TEST(PoolOffline, UnreachableServerThrowsAtConstruction) {
    EXPECT_THROW(ConnectionPool(kUnreachableDb, 2, 100ms), DbError);
}

class PoolTest : public DbTest {};

TEST_F(PoolTest, LeaseGivesWorkingConnection) {
    ConnectionPool pool(url(), 2, 1s);
    auto lease = pool.acquire();
    EXPECT_EQ(lease->exec("SELECT 1").value(0, 0), "1");
}

TEST_F(PoolTest, ReleasedConnectionIsReused) {
    ConnectionPool pool(url(), 1, 1s);
    Connection *first = nullptr;
    {
        auto lease = pool.acquire();
        first = &*lease;
    }
    auto lease = pool.acquire();
    EXPECT_EQ(&*lease, first);
}

TEST_F(PoolTest, AcquireTimesOutWhenExhausted) {
    ConnectionPool pool(url(), 1, 100ms);
    auto held = pool.acquire();

    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(pool.acquire(), PoolTimeout);
    EXPECT_GE(std::chrono::steady_clock::now() - start, 100ms);
}

TEST_F(PoolTest, MovedLeaseReturnsConnectionOnce) {
    ConnectionPool pool(url(), 1, 100ms);
    {
        auto original = pool.acquire();
        auto moved = std::move(original);
    }
    auto only = pool.acquire();
    EXPECT_THROW(pool.acquire(), PoolTimeout);
}

TEST_F(PoolTest, WaiterWakesWhenConnectionReleased) {
    ConnectionPool pool(url(), 1, 2s);
    std::atomic<bool> acquired{false};
    std::thread waiter;
    {
        auto held = pool.acquire();
        waiter = std::thread([&] {
            auto lease = pool.acquire();
            acquired = true;
        });
        std::this_thread::sleep_for(100ms);
        EXPECT_FALSE(acquired);
    }
    waiter.join();
    EXPECT_TRUE(acquired);
}

TEST_F(PoolTest, ResetsConnectionReturnedMidTransaction) {
    ConnectionPool pool(url(), 1, 1s);
    {
        auto lease = pool.acquire();
        lease->exec("BEGIN");
        lease->exec("CREATE TEMP TABLE leaked (v int)");
        EXPECT_FALSE(lease->idle());
    }
    auto lease = pool.acquire();
    EXPECT_TRUE(lease->idle());
    EXPECT_THROW(lease->exec("SELECT * FROM leaked"), DbError);
}

TEST_F(PoolTest, ReconnectsBrokenConnectionOnAcquire) {
    ConnectionPool pool(url(), 1, 1s);
    {
        auto lease = pool.acquire();
        const auto pid = std::string(
            lease->exec("SELECT pg_backend_pid()").value(0, 0));
        Connection killer(url());
        killer.exec("SELECT pg_terminate_backend($1::int)", {pid});
        EXPECT_THROW(lease->exec("SELECT 1"), DbError);
        EXPECT_FALSE(lease->healthy());
    }
    auto lease = pool.acquire();
    EXPECT_TRUE(lease->healthy());
    EXPECT_EQ(lease->exec("SELECT 1").value(0, 0), "1");
}

TEST_F(PoolTest, ConcurrentLeasesNeverShareConnection) {
    constexpr std::size_t kPoolSize = 4;
    constexpr int kThreads = 16;
    constexpr int kIterations = 50;

    ConnectionPool pool(url(), kPoolSize, 5s);
    std::mutex mutex;
    std::set<Connection *> inUse;
    std::atomic<int> overlaps{0};
    std::atomic<int> completed{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kIterations; ++i) {
                auto lease = pool.acquire();
                {
                    std::lock_guard lock(mutex);
                    if (!inUse.insert(&*lease).second)
                        ++overlaps;
                    EXPECT_LE(inUse.size(), kPoolSize);
                }
                lease->exec("SELECT pg_sleep(0.001)");
                {
                    std::lock_guard lock(mutex);
                    inUse.erase(&*lease);
                }
                ++completed;
            }
        });
    }
    for (auto &thread : threads)
        thread.join();

    EXPECT_EQ(overlaps, 0);
    EXPECT_EQ(completed, kThreads * kIterations);
}
