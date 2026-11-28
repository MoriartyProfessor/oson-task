#ifndef MINI_WALLET_RESPONSE_HPP
#define MINI_WALLET_RESPONSE_HPP

#include <boost/beast/http.hpp>

#include <string>
#include <string_view>

namespace mini_wallet {

using Request = boost::beast::http::request<boost::beast::http::string_body>;
using Response = boost::beast::http::response<boost::beast::http::string_body>;

Response jsonResponse(boost::beast::http::status status, std::string body);
Response errorResponse(boost::beast::http::status status,
                       std::string_view message);

} // namespace mini_wallet

#endif