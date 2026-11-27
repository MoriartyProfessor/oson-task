#include "session.hpp"

#include <boost/asio/dispatch.hpp>
#include <spdlog/spdlog.h>

#include <chrono>
#include <string_view>

namespace mini_wallet {

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = net::ip::tcp;

namespace {

constexpr auto kTimeout = std::chrono::seconds(30);
constexpr std::uint64_t kBodyLimit = 1024 * 1024;

std::string_view sv(beast::string_view s) { return {s.data(), s.size()}; }

std::string endpointToString(const tcp::socket &socket) {
    beast::error_code ec;
    const auto ep = socket.remote_endpoint(ec);
    if (ec)
        return "unknown";
    return ep.address().to_string() + ":" + std::to_string(ep.port());
}

} // namespace

Session::Session(tcp::socket &&socket)
    : stream_(std::move(socket)), remote_(endpointToString(stream_.socket())) {}

void Session::run() {
    spdlog::debug("Connection opened: {}", remote_);
    net::dispatch(
        stream_.get_executor(),
        beast::bind_front_handler(&Session::doRead, shared_from_this()));
}

void Session::doRead() {
    parser_.emplace();
    parser_->body_limit(kBodyLimit);

    stream_.expires_after(kTimeout);

    http::async_read(
        stream_, buffer_, *parser_,
        beast::bind_front_handler(&Session::onRead, shared_from_this()));
}

void Session::onRead(beast::error_code ec, std::size_t) {
    if (ec == http::error::end_of_stream)
        return doClose();

    if (ec) {
        if (ec != beast::error::timeout)
            spdlog::warn("Read from {} failed: {}", remote_, ec.message());
        return;
    }

    auto req = parser_->release();
    logRequest(req);

    http::response<http::string_body> res{http::status::not_implemented,
                                          req.version()};
    res.set(http::field::content_type, "application/json");
    res.keep_alive(req.keep_alive());
    res.body() = R"({"error":"not implemented"})";
    res.prepare_payload();

    sendResponse(std::move(res));
}

void Session::logRequest(const http::request<http::string_body> &req) const {
    spdlog::info("{} {} {} HTTP/{}.{} body={}B", remote_,
                 sv(req.method_string()), sv(req.target()), req.version() / 10,
                 req.version() % 10, req.body().size());

    if (spdlog::should_log(spdlog::level::debug)) {
        for (const auto &field : req)
            spdlog::debug("  {}: {}", sv(field.name_string()),
                          sv(field.value()));
        if (!req.body().empty())
            spdlog::debug("  body: {}", req.body());
    }
}

void Session::sendResponse(http::response<http::string_body> &&res) {
    response_ = std::move(res);
    const bool keepAlive = response_.keep_alive();

    http::async_write(stream_, response_,
                      beast::bind_front_handler(&Session::onWrite,
                                                shared_from_this(), keepAlive));
}

void Session::onWrite(bool keepAlive, beast::error_code ec, std::size_t) {
    if (ec) {
        spdlog::warn("Write to {} failed: {}", remote_, ec.message());
        return;
    }

    if (!keepAlive)
        return doClose();

    doRead();
}

void Session::doClose() {
    beast::error_code ec;
    stream_.socket().shutdown(tcp::socket::shutdown_send, ec);
    spdlog::debug("Connection closed: {}", remote_);
}

} // namespace mini_wallet