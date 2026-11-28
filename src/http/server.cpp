#include "server.hpp"
#include "session.hpp"

#include <boost/asio/strand.hpp>
#include <boost/beast/core/bind_handler.hpp>
#include <spdlog/spdlog.h>

namespace mini_wallet {

namespace net = boost::asio;
namespace beast = boost::beast;
using tcp = net::ip::tcp;

Server::Server(boost::asio::io_context &ioc,
               const boost::asio::ip::tcp::endpoint &endpoint,
               const Router &router, net::any_io_executor worker)
    : ioc_(ioc), acceptor_(net::make_strand(ioc)), router_(router),
      worker_(std::move(worker)) {
    acceptor_.open(endpoint.protocol());
    acceptor_.set_option(net::socket_base::reuse_address(true));
    acceptor_.bind(endpoint);
    acceptor_.listen(net::socket_base::max_listen_connections);

    spdlog::info("Listening on {}:{}", endpoint.address().to_string(),
                 endpoint.port());
}

void Server::run() { doAccept(); }

void Server::doAccept() {
    acceptor_.async_accept(
        net::make_strand(ioc_),
        beast::bind_front_handler(&Server::onAccept, shared_from_this()));
}

void Server::onAccept(beast::error_code ec, tcp::socket socket) {
    if (ec) {
        if (ec == net::error::operation_aborted)
            return;
        spdlog::warn("Accept failed: {}", ec.message());
    } else {
        std::make_shared<Session>(std::move(socket), router_, worker_)->run();
    }

    doAccept();
}

} // namespace mini_wallet