#include "session.hpp"

#include <boost/asio/dispatch.hpp>
#include <boost/asio/post.hpp>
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
constexpr auto kDrainTimeout = std::chrono::seconds(5);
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

Session::Session(tcp::socket &&socket, const Router &router,
                 net::any_io_executor worker)
    : router_(router), worker_(std::move(worker)), stream_(std::move(socket)),
      remote_(endpointToString(stream_.socket())) {}

void Session::run() {
    spdlog::debug("Connection opened: {}", remote_);
    net::dispatch(
        stream_.get_executor(),
        beast::bind_front_handler(&Session::doRead, shared_from_this()));
}

void Session::stop() {
    net::post(stream_.get_executor(), [self = shared_from_this()] {
        self->stopping_ = true;
        if (self->reading_)
            self->stream_.cancel();
    });
}

void Session::doRead() {
    if (stopping_)
        return doClose();

    reading_ = true;
    parser_.emplace();
    parser_->body_limit(kBodyLimit);

    stream_.expires_after(kTimeout);

    http::async_read(
        stream_, buffer_, *parser_,
        beast::bind_front_handler(&Session::onRead, shared_from_this()));
}

void Session::onRead(beast::error_code ec, std::size_t) {
    reading_ = false;

    if (ec && stopping_) {
        spdlog::debug("Connection closed for shutdown: {}", remote_);
        return;
    }

    if (ec == http::error::end_of_stream)
        return doClose();

    if (ec == http::error::body_limit) {
        spdlog::warn("{} {} {} rejected: body exceeds {} bytes", remote_,
                     sv(parser_->get().method_string()),
                     sv(parser_->get().target()), kBodyLimit);
        return sendError(http::status::payload_too_large,
                         "request body too large", parser_->get().version(),
                         false);
    }

    if (ec) {
        if (ec != beast::error::timeout)
            spdlog::warn("Read from {} failed: {}", remote_, ec.message());
        return;
    }

    auto req = parser_->release();
    logRequest(req);

    net::post(worker_, [self = shared_from_this(), req = std::move(req),
                        io = net::prefer(
                            stream_.get_executor(),
                            net::execution::outstanding_work.tracked)]() mutable {
        auto res = self->router_.route(req);
        net::post(io, [self = std::move(self), res = std::move(res)]() mutable {
            self->sendResponse(std::move(res));
        });
    });
}

void Session::sendError(http::status status, std::string_view message,
                        unsigned version, bool keepAlive) {
    auto res = errorResponse(status, message);
    res.version(version);
    res.keep_alive(keepAlive);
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
    if (stopping_)
        response_.keep_alive(false);
    const bool keepAlive = response_.keep_alive();

    stream_.expires_after(kTimeout);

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

    stream_.expires_after(kDrainTimeout);
    doDrain();
}

void Session::doDrain() {
    stream_.async_read_some(
        net::buffer(drain_),
        beast::bind_front_handler(&Session::onDrain, shared_from_this()));
}

void Session::onDrain(beast::error_code ec, std::size_t) {
    if (ec) {
        spdlog::debug("Connection closed: {}", remote_);
        return;
    }

    doDrain();
}

} // namespace mini_wallet