#include "handlers.hpp"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace mini_wallet {

namespace http = boost::beast::http;

namespace {

using db::WalletError;
using Code = WalletError::Code;
using Writer = rapidjson::Writer<rapidjson::StringBuffer>;

class RequestError : public std::runtime_error {
  public:
    RequestError(http::status status, const std::string &message)
        : std::runtime_error(message), status_(status) {}

    http::status status() const noexcept { return status_; }

  private:
    http::status status_;
};

rapidjson::Document parseBody(const Request &req) {
    const std::string_view type(req[http::field::content_type].data(),
                                req[http::field::content_type].size());
    if (type.substr(0, type.find(';')) != "application/json")
        throw RequestError(http::status::unsupported_media_type,
                           "content type must be application/json");

    rapidjson::Document doc;
    doc.Parse(req.body().data(), req.body().size());
    if (doc.HasParseError() || !doc.IsObject())
        throw RequestError(http::status::bad_request,
                           "body must be a JSON object");
    return doc;
}

std::string stringField(const rapidjson::Document &doc, const char *name) {
    const auto it = doc.FindMember(name);
    if (it == doc.MemberEnd() || !it->value.IsString())
        throw RequestError(http::status::bad_request,
                           std::string("'") + name + "' must be a string");
    return {it->value.GetString(), it->value.GetStringLength()};
}

std::int64_t amountField(const rapidjson::Document &doc) {
    const auto it = doc.FindMember("amount");
    if (it == doc.MemberEnd() || !it->value.IsInt64())
        throw RequestError(http::status::bad_request,
                           "'amount' must be an integer number of tiyin");
    return it->value.GetInt64();
}

void put(Writer &writer, const char *key, const std::string &value) {
    writer.Key(key);
    writer.String(value.data(), static_cast<rapidjson::SizeType>(value.size()));
}

void put(Writer &writer, const char *key, std::int64_t value) {
    writer.Key(key);
    writer.Int64(value);
}

template <typename Fill> Response json(http::status status, Fill &&fill) {
    rapidjson::StringBuffer buffer;
    Writer writer(buffer);
    writer.StartObject();
    fill(writer);
    writer.EndObject();
    return jsonResponse(status, buffer.GetString());
}

Response walletResponse(http::status status, const db::Wallet &wallet) {
    return json(status, [&](Writer &w) {
        put(w, "id", wallet.id);
        put(w, "owner", wallet.owner);
        put(w, "balance", wallet.balance);
    });
}

http::status statusOf(Code code) {
    switch (code) {
    case Code::NotFound:
        return http::status::not_found;
    case Code::InvalidOwner:
    case Code::InvalidAmount:
    case Code::SameWallet:
        return http::status::unprocessable_entity;
    case Code::InsufficientFunds:
    case Code::BalanceOverflow:
        return http::status::conflict;
    }
    return http::status::internal_server_error;
}

template <typename Body> Response handled(Body &&body) {
    try {
        return body();
    } catch (const RequestError &e) {
        return errorResponse(e.status(), e.what());
    } catch (const WalletError &e) {
        return errorResponse(statusOf(e.code()), e.what());
    } catch (const db::PoolTimeout &) {
        return errorResponse(http::status::service_unavailable,
                             "service is busy, try again later");
    }
}

} // namespace

void addWalletRoutes(Router &router, db::WalletRepository &wallets) {
    router
        .add(http::verb::post, "/wallets",
             [&wallets](const Request &req, const PathParams &) {
                 return handled([&] {
                     const auto owner = stringField(parseBody(req), "owner");
                     return walletResponse(http::status::created,
                                           wallets.create(owner));
                 });
             })
        .add(http::verb::get, "/wallets/{id}",
             [&wallets](const Request &, const PathParams &params) {
                 return handled([&] {
                     return walletResponse(http::status::ok,
                                           wallets.find(params.at("id")));
                 });
             })
        .add(http::verb::post, "/wallets/{id}/topup",
             [&wallets](const Request &req, const PathParams &params) {
                 return handled([&] {
                     const auto &id = params.at("id");
                     const auto balance =
                         wallets.topup(id, amountField(parseBody(req)));
                     return json(http::status::ok, [&](Writer &w) {
                         put(w, "id", id);
                         put(w, "balance", balance);
                     });
                 });
             })
        .add(http::verb::post, "/transfers",
             [&wallets](const Request &req, const PathParams &) {
                 return handled([&] {
                     const auto doc = parseBody(req);
                     const auto from = stringField(doc, "from");
                     const auto to = stringField(doc, "to");
                     const auto amount = amountField(doc);
                     const auto transfer = wallets.transfer(from, to, amount);
                     return json(http::status::created, [&](Writer &w) {
                         put(w, "id", transfer.id);
                         put(w, "from", from);
                         put(w, "to", to);
                         put(w, "amount", amount);
                         put(w, "from_balance", transfer.fromBalance);
                         put(w, "to_balance", transfer.toBalance);
                     });
                 });
             });
}

} // namespace mini_wallet
