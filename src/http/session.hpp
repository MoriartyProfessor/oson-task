#ifndef MINI_WALLET_SESSION_HPP
#define MINI_WALLET_SESSION_HPP

#include "router.hpp"

#include <boost/asio/any_io_executor.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace mini_wallet {

class Session : public std::enable_shared_from_this<Session> {
  public:
    Session(boost::asio::ip::tcp::socket &&socket, const Router &router,
            boost::asio::any_io_executor worker);

    void run();
    void stop();

  private:
    void doRead();
    void onRead(boost::beast::error_code ec, std::size_t bytes);
    void sendError(boost::beast::http::status status, std::string_view message,
                   unsigned version, bool keepAlive);
    void logRequest(
        const boost::beast::http::request<boost::beast::http::string_body> &req)
        const;
    void sendResponse(
        boost::beast::http::response<boost::beast::http::string_body> &&res);
    void onWrite(bool keepAlive, boost::beast::error_code ec,
                 std::size_t bytes);
    void doClose();
    void doDrain();
    void onDrain(boost::beast::error_code ec, std::size_t bytes);

    const Router &router_;
    boost::asio::any_io_executor worker_;
    boost::beast::tcp_stream stream_;
    boost::beast::flat_buffer buffer_;
    std::optional<
        boost::beast::http::request_parser<boost::beast::http::string_body>>
        parser_;
    boost::beast::http::response<boost::beast::http::string_body> response_;
    std::array<char, 4096> drain_{};
    std::string remote_;
    bool reading_ = false;
    bool stopping_ = false;
};

} // namespace mini_wallet

#endif