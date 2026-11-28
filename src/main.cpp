#include "db/pool.hpp"
#include "db/wallets.hpp"
#include "http/response.hpp"
#include "http/router.hpp"
#include "http/server.hpp"

#include <chrono>
#include <cstdlib>
#include <exception>
#include <memory>
#include <spdlog/spdlog.h>

namespace {

constexpr std::size_t kDbPoolSize = 8;
constexpr std::chrono::milliseconds kDbAcquireTimeout{2000};

mini_wallet::Router makeRouter() {
    namespace http = boost::beast::http;
    using mini_wallet::PathParams;
    using mini_wallet::Request;

    const auto notImplemented = [](const Request &, const PathParams &) {
        return mini_wallet::errorResponse(http::status::not_implemented,
                                          "not implemented");
    };

    mini_wallet::Router router;
    router.add(http::verb::post, "/wallets", notImplemented)
        .add(http::verb::get, "/wallets/{id}", notImplemented)
        .add(http::verb::post, "/wallets/{id}/topup", notImplemented)
        .add(http::verb::get, "/wallets/{id}/history", notImplemented)
        .add(http::verb::post, "/transfers", notImplemented);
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

    const auto router = makeRouter();
    boost::asio::io_context ioc;
    std::make_shared<mini_wallet::Server>(
        ioc, boost::asio::ip::tcp::endpoint{boost::asio::ip::tcp::v4(), 8080},
        router)
        ->run();
    ioc.run();
    return 0;
}