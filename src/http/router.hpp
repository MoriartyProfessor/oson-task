#ifndef MINI_WALLET_ROUTER_HPP
#define MINI_WALLET_ROUTER_HPP

#include "response.hpp"

#include <boost/beast/http/verb.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mini_wallet {

using PathParams = std::unordered_map<std::string, std::string>;
using Handler = std::function<Response(const Request &, const PathParams &)>;

class Router {
  public:
    Router &add(boost::beast::http::verb method, std::string_view pattern,
                Handler handler);

    Response route(const Request &req) const;

  private:
    struct Segment {
        std::string text;
        bool isParam;
    };

    struct Route {
        boost::beast::http::verb method;
        std::vector<Segment> segments;
        Handler handler;
    };

    Response dispatch(const Request &req) const;

    static bool matches(const Route &route,
                        const std::vector<std::string_view> &parts);
    static PathParams bind(const Route &route,
                           const std::vector<std::string_view> &parts);

    std::vector<Route> routes_;
};

} // namespace mini_wallet

#endif