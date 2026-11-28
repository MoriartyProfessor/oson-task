#include "http/router.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

using namespace mini_wallet;
namespace http = boost::beast::http;

namespace {

Request makeRequest(http::verb method, std::string_view target) {
    return Request{method, target, 11};
}

Router makeRouter() {
    Router router;
    router
        .add(http::verb::post, "/wallets",
             [](const Request &, const PathParams &) {
                 return jsonResponse(http::status::created, "create");
             })
        .add(http::verb::get, "/wallets/{id}",
             [](const Request &, const PathParams &params) {
                 return jsonResponse(http::status::ok, params.at("id"));
             })
        .add(http::verb::post, "/wallets/{id}/topup",
             [](const Request &, const PathParams &params) {
                 return jsonResponse(http::status::ok,
                                     "topup:" + params.at("id"));
             })
        .add(http::verb::get, "/boom", [](const Request &, const PathParams &) {
            throw std::runtime_error("boom");
            return Response{};
        });
    return router;
}

} // namespace

TEST(Router, MatchesLiteralRoute) {
    const auto res = makeRouter().route(makeRequest(http::verb::post, "/wallets"));
    EXPECT_EQ(res.result(), http::status::created);
    EXPECT_EQ(res.body(), "create");
}

TEST(Router, ExtractsPathParameter) {
    const auto res =
        makeRouter().route(makeRequest(http::verb::get, "/wallets/42"));
    EXPECT_EQ(res.result(), http::status::ok);
    EXPECT_EQ(res.body(), "42");
}

TEST(Router, MatchesNestedRoute) {
    const auto res =
        makeRouter().route(makeRequest(http::verb::post, "/wallets/7/topup"));
    EXPECT_EQ(res.body(), "topup:7");
}

TEST(Router, IgnoresQueryString) {
    const auto res = makeRouter().route(
        makeRequest(http::verb::get, "/wallets/42?limit=10&offset=0"));
    EXPECT_EQ(res.body(), "42");
}

TEST(Router, UnknownPathIsNotFound) {
    const auto res =
        makeRouter().route(makeRequest(http::verb::get, "/accounts"));
    EXPECT_EQ(res.result(), http::status::not_found);
}

TEST(Router, EmptyParameterIsNotFound) {
    const auto res =
        makeRouter().route(makeRequest(http::verb::post, "/wallets//topup"));
    EXPECT_EQ(res.result(), http::status::not_found);
}

TEST(Router, TrailingSlashIsNotFound) {
    const auto res =
        makeRouter().route(makeRequest(http::verb::get, "/wallets/42/"));
    EXPECT_EQ(res.result(), http::status::not_found);
}

TEST(Router, WrongMethodIsNotAllowed) {
    const auto res =
        makeRouter().route(makeRequest(http::verb::delete_, "/wallets/42"));
    EXPECT_EQ(res.result(), http::status::method_not_allowed);
    EXPECT_EQ(res[http::field::allow], "GET");
}

TEST(Router, InvalidTargetIsBadRequest) {
    const auto res = makeRouter().route(makeRequest(http::verb::get, "*"));
    EXPECT_EQ(res.result(), http::status::bad_request);
}

TEST(Router, HandlerExceptionIsInternalError) {
    const auto res = makeRouter().route(makeRequest(http::verb::get, "/boom"));
    EXPECT_EQ(res.result(), http::status::internal_server_error);
    EXPECT_EQ(res.body(), R"({"error":"internal server error"})");
}

TEST(Router, CopiesVersionAndKeepAlive) {
    auto req = makeRequest(http::verb::get, "/wallets/42");
    req.version(10);
    req.keep_alive(false);
    const auto res = makeRouter().route(req);
    EXPECT_EQ(res.version(), 10u);
    EXPECT_FALSE(res.keep_alive());
    EXPECT_EQ(res[http::field::content_length], "2");
}

TEST(Router, RejectsInvalidPattern) {
    Router router;
    const Handler handler = [](const Request &, const PathParams &) {
        return Response{};
    };
    EXPECT_THROW(router.add(http::verb::get, "wallets", handler),
                 std::invalid_argument);
    EXPECT_THROW(router.add(http::verb::get, "/wallets//x", handler),
                 std::invalid_argument);
}

TEST(Response, EscapesErrorMessage) {
    const auto res = errorResponse(http::status::bad_request, "bad \"x\"");
    EXPECT_EQ(res.body(), R"({"error":"bad \"x\""})");
    EXPECT_EQ(res[http::field::content_type], "application/json");
}