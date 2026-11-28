#include "response.hpp"

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace mini_wallet {

namespace http = boost::beast::http;

Response jsonResponse(http::status status, std::string body) {
    Response res{status, 11};
    res.set(http::field::content_type, "application/json");
    res.body() = std::move(body);
    return res;
}

Response errorResponse(http::status status, std::string_view message) {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    writer.StartObject();
    writer.Key("error");
    writer.String(message.data(),
                  static_cast<rapidjson::SizeType>(message.size()));
    writer.EndObject();
    return jsonResponse(status, buffer.GetString());
}

} // namespace mini_wallet