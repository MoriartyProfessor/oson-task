#include "http/response.hpp"
#include "http/router.hpp"
#include "http/server.hpp"

#include <memory>
#include <spdlog/spdlog.h>

namespace {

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
    const auto router = makeRouter();
    boost::asio::io_context ioc;
    std::make_shared<mini_wallet::Server>(
        ioc, boost::asio::ip::tcp::endpoint{boost::asio::ip::tcp::v4(), 8080},
        router)
        ->run();
    ioc.run();
    return 0;
}