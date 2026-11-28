#include "config.hpp"
#include "db/pool.hpp"
#include "db/wallets.hpp"
#include "http/handlers.hpp"
#include "http/router.hpp"
#include "http/server.hpp"

#include <boost/asio/signal_set.hpp>
#include <boost/asio/thread_pool.hpp>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <csignal>
#include <cstdlib>
#include <exception>
#include <memory>
#include <thread>
#include <vector>

namespace {

mini_wallet::Router makeRouter(mini_wallet::db::WalletRepository &wallets) {
    mini_wallet::Router router;
    mini_wallet::addWalletRoutes(router, wallets);
    return router;
}

void setupLogging(const mini_wallet::Config &config) {
    auto logger =
        config.logFile
            ? spdlog::basic_logger_mt("mini_wallet", *config.logFile)
            : spdlog::stdout_color_mt("mini_wallet");
    logger->set_level(config.logLevel);
    logger->flush_on(config.logLevel);
    spdlog::set_default_logger(std::move(logger));
}

} // namespace

int main() {
    mini_wallet::Config config;
    try {
        config = mini_wallet::loadConfigFromEnv();
        setupLogging(config);
    } catch (const std::exception &e) {
        spdlog::critical("Configuration failed: {}", e.what());
        return EXIT_FAILURE;
    }

    spdlog::info("MiniWallet starting");
    spdlog::info("Config: port={} db_pool_size={} db_acquire_timeout_ms={} "
                 "io_threads={} log_level={} log_file={}",
                 config.port, config.dbPoolSize,
                 config.dbAcquireTimeout.count(), config.ioThreads,
                 spdlog::level::to_string_view(config.logLevel),
                 config.logFile.value_or("<console>"));

    std::unique_ptr<mini_wallet::db::ConnectionPool> pool;
    try {
        pool = std::make_unique<mini_wallet::db::ConnectionPool>(
            config.dbUrl, config.dbPoolSize, config.dbAcquireTimeout);
    } catch (const std::exception &e) {
        spdlog::critical("Database setup failed: {}", e.what());
        return EXIT_FAILURE;
    }
    mini_wallet::db::WalletRepository wallets(*pool);

    const auto router = makeRouter(wallets);
    boost::asio::io_context ioc(static_cast<int>(config.ioThreads));
    boost::asio::thread_pool dbWorkers(config.dbPoolSize);
    std::shared_ptr<mini_wallet::Server> server;
    try {
        server = std::make_shared<mini_wallet::Server>(
            ioc,
            boost::asio::ip::tcp::endpoint{boost::asio::ip::tcp::v4(),
                                           config.port},
            router, dbWorkers.get_executor());
        server->run();
    } catch (const std::exception &e) {
        spdlog::critical("Server setup failed: {}", e.what());
        return EXIT_FAILURE;
    }

    boost::asio::signal_set signals(ioc, SIGINT, SIGTERM);
    signals.async_wait([&](const boost::system::error_code &ec, int signal) {
        if (ec)
            return;
        spdlog::info("Received signal {}, shutting down", signal);
        boost::system::error_code ignored;
        signals.clear(ignored);
        server->stop();
    });

    std::vector<std::thread> ioThreads;
    ioThreads.reserve(config.ioThreads - 1);
    for (std::size_t i = 1; i < config.ioThreads; ++i)
        ioThreads.emplace_back([&ioc] { ioc.run(); });
    ioc.run();
    for (auto &thread : ioThreads)
        thread.join();

    dbWorkers.join();
    spdlog::info("MiniWallet stopped");
    return 0;
}
