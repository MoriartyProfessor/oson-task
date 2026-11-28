#include "db/pool.hpp"
#include "db/wallets.hpp"
#include "http/handlers.hpp"
#include "http/router.hpp"
#include "http/server.hpp"

#include <boost/asio/thread_pool.hpp>

#include <chrono>
#include <cstdlib>
#include <exception>
#include <memory>
#include <spdlog/spdlog.h>

namespace {

constexpr std::size_t kDbPoolSize = 8;
constexpr std::chrono::milliseconds kDbAcquireTimeout{2000};

mini_wallet::Router makeRouter(mini_wallet::db::WalletRepository &wallets) {
    mini_wallet::Router router;
    mini_wallet::addWalletRoutes(router, wallets);
    return router;
}

} // namespace

int main() {
    spdlog::info("MiniWallet starting");

    const char *dbUrl = std::getenv("MINI_WALLET_DB_URL");
    if (!dbUrl || !*dbUrl) {
        spdlog::critical("MINI_WALLET_DB_URL is not set");
        return EXIT_FAILURE;
    }

    std::unique_ptr<mini_wallet::db::ConnectionPool> pool;
    try {
        pool = std::make_unique<mini_wallet::db::ConnectionPool>(
            dbUrl, kDbPoolSize, kDbAcquireTimeout);
    } catch (const std::exception &e) {
        spdlog::critical("Database setup failed: {}", e.what());
        return EXIT_FAILURE;
    }
    mini_wallet::db::WalletRepository wallets(*pool);

    const auto router = makeRouter(wallets);
    boost::asio::io_context ioc;
    boost::asio::thread_pool dbWorkers(kDbPoolSize);
    std::make_shared<mini_wallet::Server>(
        ioc, boost::asio::ip::tcp::endpoint{boost::asio::ip::tcp::v4(), 8080},
        router, dbWorkers.get_executor())
        ->run();
    ioc.run();
    return 0;
}