#ifndef MINI_WALLET_SESSION_HPP
#define MINI_WALLET_SESSION_HPP

#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include <memory>
#include <optional>
#include <string>

namespace mini_wallet {

class Session : public std::enable_shared_from_this<Session> {
  public:
    explicit Session(boost::asio::ip::tcp::socket &&socket);

    void run();

  private:
    void doRead();
    void onRead(boost::beast::error_code ec, std::size_t bytes);
    void logRequest(
        const boost::beast::http::request<boost::beast::http::string_body> &req)
        const;
    void sendResponse(
        boost::beast::http::response<boost::beast::http::string_body> &&res);
    void onWrite(bool keepAlive, boost::beast::error_code ec,
                 std::size_t bytes);
    void doClose();

    boost::beast::tcp_stream stream_;
    boost::beast::flat_buffer buffer_;
    std::optional<
        boost::beast::http::request_parser<boost::beast::http::string_body>>
        parser_;
    boost::beast::http::response<boost::beast::http::string_body> response_;
    std::string remote_;
};

} // namespace mini_wallet

#endif