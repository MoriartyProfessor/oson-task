#include "server.hpp"
#include "session.hpp"

#include <boost/asio/post.hpp>
#include <boost/asio/strand.hpp>
#include <boost/beast/core/bind_handler.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>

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

void Server::stop() {
    net::post(acceptor_.get_executor(), [self = shared_from_this()] {
        if (self->stopped_)
            return;
        self->stopped_ = true;

        beast::error_code ec;
        self->acceptor_.close(ec);

        std::size_t open = 0;
        for (const auto &weak : self->sessions_) {
            if (const auto session = weak.lock()) {
                session->stop();
                ++open;
            }
        }
        self->sessions_.clear();
        spdlog::info("Stopped accepting; closing {} open connection(s)", open);
    });
}

void Server::doAccept() {
    acceptor_.async_accept(
        net::make_strand(ioc_),
        beast::bind_front_handler(&Server::onAccept, shared_from_this()));
}

void Server::onAccept(beast::error_code ec, tcp::socket socket) {
    if (stopped_)
        return;

    if (ec) {
        if (ec == net::error::operation_aborted)
            return;
        spdlog::warn("Accept failed: {}", ec.message());
    } else {
        sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(),
                                       [](const std::weak_ptr<Session> &s) {
                                           return s.expired();
                                       }),
                        sessions_.end());
        auto session =
            std::make_shared<Session>(std::move(socket), router_, worker_);
        sessions_.push_back(session);
        session->run();
    }

    doAccept();
}

} // namespace mini_wallet