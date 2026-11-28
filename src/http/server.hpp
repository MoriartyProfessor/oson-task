#ifndef MINI_WALLET_SERVER_HPP
#define MINI_WALLET_SERVER_HPP

#include "router.hpp"

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/error.hpp>

#include <memory>

namespace mini_wallet {

class Server : public std::enable_shared_from_this<Server> {
  public:
    Server(boost::asio::io_context &ioc,
           const boost::asio::ip::tcp::endpoint &endpoint,
           const Router &router);

    void run();

  private:
    void doAccept();
    void onAccept(boost::beast::error_code ec,
                  boost::asio::ip::tcp::socket socket);

    boost::asio::io_context &ioc_;
    boost::asio::ip::tcp::acceptor acceptor_;
    const Router &router_;
};

} // namespace mini_wallet

#endif