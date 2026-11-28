#include "router.hpp"

#include <spdlog/spdlog.h>

#include <exception>
#include <optional>
#include <stdexcept>

namespace mini_wallet {

namespace http = boost::beast::http;

namespace {

std::optional<std::vector<std::string_view>> splitPath(std::string_view path) {
    if (path.empty() || path.front() != '/')
        return std::nullopt;

    path.remove_prefix(1);
    std::vector<std::string_view> parts;
    if (path.empty())
        return parts;

    while (true) {
        const auto slash = path.find('/');
        parts.push_back(path.substr(0, slash));
        if (slash == std::string_view::npos)
            break;
        path.remove_prefix(slash + 1);
    }
    return parts;
}

bool isParam(std::string_view segment) {
    return segment.size() > 2 && segment.front() == '{' &&
           segment.back() == '}';
}

} // namespace

Router &Router::add(http::verb method, std::string_view pattern,
                    Handler handler) {
    const auto parts = splitPath(pattern);
    if (!parts)
        throw std::invalid_argument("route pattern must start with '/'");

    Route route{method, {}, std::move(handler)};
    for (const auto part : *parts) {
        if (part.empty())
            throw std::invalid_argument("route pattern has empty segment");
        if (isParam(part))
            route.segments.push_back(
                {std::string(part.substr(1, part.size() - 2)), true});
        else
            route.segments.push_back({std::string(part), false});
    }

    routes_.push_back(std::move(route));
    return *this;
}

Response Router::route(const Request &req) const {
    auto res = dispatch(req);
    res.version(req.version());
    res.keep_alive(req.keep_alive());
    res.prepare_payload();
    return res;
}

Response Router::dispatch(const Request &req) const {
    const std::string_view target(req.target().data(), req.target().size());
    const auto parts = splitPath(target.substr(0, target.find('?')));
    if (!parts)
        return errorResponse(http::status::bad_request,
                             "invalid request target");

    std::string allow;
    for (const auto &route : routes_) {
        if (!matches(route, *parts))
            continue;

        if (route.method != req.method()) {
            const auto name = http::to_string(route.method);
            if (!allow.empty())
                allow += ", ";
            allow.append(name.data(), name.size());
            continue;
        }

        try {
            return route.handler(req, bind(route, *parts));
        } catch (const std::exception &e) {
            spdlog::error("Handler for {} failed: {}", target, e.what());
            return errorResponse(http::status::internal_server_error,
                                 "internal server error");
        }
    }

    if (allow.empty())
        return errorResponse(http::status::not_found, "not found");

    auto res =
        errorResponse(http::status::method_not_allowed, "method not allowed");
    res.set(http::field::allow, allow);
    return res;
}

bool Router::matches(const Route &route,
                     const std::vector<std::string_view> &parts) {
    if (route.segments.size() != parts.size())
        return false;

    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto &segment = route.segments[i];
        if (segment.isParam ? parts[i].empty() : segment.text != parts[i])
            return false;
    }
    return true;
}

PathParams Router::bind(const Route &route,
                        const std::vector<std::string_view> &parts) {
    PathParams params;
    for (std::size_t i = 0; i < parts.size(); ++i)
        if (route.segments[i].isParam)
            params.emplace(route.segments[i].text, std::string(parts[i]));
    return params;
}

} // namespace mini_wallet