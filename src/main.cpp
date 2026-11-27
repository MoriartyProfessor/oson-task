#include "http/server.hpp"

#include <memory>
#include <spdlog/spdlog.h>

int main() {
    spdlog::info("MiniWallet starting");
    boost::asio::io_context ioc;
    std::make_shared<mini_wallet::Server>(
        ioc, boost::asio::ip::tcp::endpoint{boost::asio::ip::tcp::v4(), 8080})
        ->run();
    ioc.run();
    return 0;
}