#include "../db/test_db.hpp"
#include "db/wallets.hpp"
#include "http/handlers.hpp"

#include <gtest/gtest.h>
#include <rapidjson/document.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

using namespace mini_wallet;
using mini_wallet::test::DbTest;
using namespace std::chrono_literals;
namespace http = boost::beast::http;

namespace {

constexpr const char *kOwner = "998901234567";
constexpr const char *kUnknownId = "00000000-0000-0000-0000-000000000000";

rapidjson::Document parse(const Response &res) {
    rapidjson::Document doc;
    doc.Parse(res.body().data(), res.body().size());
    EXPECT_FALSE(doc.HasParseError()) << res.body();
    EXPECT_TRUE(doc.IsObject()) << res.body();
    return doc;
}

std::string str(const rapidjson::Document &doc, const char *name) {
    return doc[name].GetString();
}

std::int64_t num(const rapidjson::Document &doc, const char *name) {
    return doc[name].GetInt64();
}

}

class HandlerTest : public DbTest {
  protected:
    void SetUp() override {
        DbTest::SetUp();
        if (IsSkipped())
            return;
        resetSchema();
        pool_ = std::make_unique<db::ConnectionPool>(url(), 4, 5s);
        wallets_ = std::make_unique<db::WalletRepository>(*pool_);
        addWalletRoutes(router_, *wallets_);
    }

    Response call(http::verb method, std::string_view target,
                  std::string body = {},
                  std::string_view contentType = "application/json") {
        Request req{method, target, 11};
        if (!contentType.empty())
            req.set(http::field::content_type, contentType);
        req.body() = std::move(body);
        req.prepare_payload();
        return router_.route(req);
    }

    Response post(std::string_view target, std::string body) {
        return call(http::verb::post, target, std::move(body));
    }

    std::string createWallet() {
        const auto res = post("/wallets", R"({"owner":"998901234567"})");
        EXPECT_EQ(res.result(), http::status::created) << res.body();
        return str(parse(res), "id");
    }

    std::string funded(std::int64_t balance) {
        const auto id = createWallet();
        wallets_->topup(id, balance);
        return id;
    }

    std::string transferBody(const std::string &from, const std::string &to,
                             const std::string &amount) {
        return R"({"from":")" + from + R"(","to":")" + to +
               R"(","amount":)" + amount + "}";
    }

    Response transferWithKey(std::string body, std::string_view key) {
        Request req{http::verb::post, "/transfers", 11};
        req.set(http::field::content_type, "application/json");
        req.set("Idempotency-Key", key);
        req.body() = std::move(body);
        req.prepare_payload();
        return router_.route(req);
    }

    std::int64_t balanceOf(const std::string &id) {
        return wallets_->find(id).balance;
    }

  private:
    std::unique_ptr<db::ConnectionPool> pool_;
    std::unique_ptr<db::WalletRepository> wallets_;
    Router router_;
};

TEST_F(HandlerTest, CreateReturnsNewWallet) {
    const auto res = post("/wallets", R"({"owner":"998901234567"})");
    EXPECT_EQ(res.result(), http::status::created);
    EXPECT_EQ(res[http::field::content_type], "application/json");
    const auto doc = parse(res);
    EXPECT_EQ(str(doc, "id").size(), 36u);
    EXPECT_EQ(str(doc, "owner"), kOwner);
    EXPECT_EQ(num(doc, "balance"), 0);
}

TEST_F(HandlerTest, CreateRejectsInvalidOwnerFormat) {
    const auto res = post("/wallets", R"({"owner":"12345"})");
    EXPECT_EQ(res.result(), http::status::unprocessable_entity);
    EXPECT_EQ(str(parse(res), "error"), "invalid owner");
}

TEST_F(HandlerTest, CreateRequiresStringOwner) {
    EXPECT_EQ(post("/wallets", R"({"owner":998901234567})").result(),
              http::status::bad_request);
    EXPECT_EQ(post("/wallets", "{}").result(), http::status::bad_request);
}

TEST_F(HandlerTest, MalformedBodyIsBadRequest) {
    for (const auto *body : {R"({"owner":)", "", "[1,2,3]", "\"text\""}) {
        const auto res = post("/wallets", body);
        EXPECT_EQ(res.result(), http::status::bad_request) << body;
        EXPECT_EQ(str(parse(res), "error"), "body must be a JSON object");
    }
}

TEST_F(HandlerTest, WrongContentTypeIsUnsupported) {
    const std::string body = R"({"owner":"998901234567"})";
    EXPECT_EQ(call(http::verb::post, "/wallets", body, "text/plain").result(),
              http::status::unsupported_media_type);
    EXPECT_EQ(call(http::verb::post, "/wallets", body, "").result(),
              http::status::unsupported_media_type);
}

TEST_F(HandlerTest, ContentTypeParametersAreAccepted) {
    const auto res = call(http::verb::post, "/wallets",
                          R"({"owner":"998901234567"})",
                          "application/json; charset=utf-8");
    EXPECT_EQ(res.result(), http::status::created);
}

TEST_F(HandlerTest, GetReturnsWallet) {
    const auto id = funded(1500);
    const auto res = call(http::verb::get, "/wallets/" + id, {}, "");
    EXPECT_EQ(res.result(), http::status::ok);
    const auto doc = parse(res);
    EXPECT_EQ(str(doc, "id"), id);
    EXPECT_EQ(str(doc, "owner"), kOwner);
    EXPECT_EQ(num(doc, "balance"), 1500);
}

TEST_F(HandlerTest, GetUnknownWalletIsNotFound) {
    for (const std::string id : {kUnknownId, "not-a-uuid"}) {
        const auto res = call(http::verb::get, "/wallets/" + id, {}, "");
        EXPECT_EQ(res.result(), http::status::not_found) << id;
        EXPECT_EQ(str(parse(res), "error"), "wallet not found");
    }
}

TEST_F(HandlerTest, TopupReturnsNewBalance) {
    const auto id = createWallet();
    post("/wallets/" + id + "/topup", R"({"amount":150000})");
    const auto res = post("/wallets/" + id + "/topup", R"({"amount":50000})");
    EXPECT_EQ(res.result(), http::status::ok);
    const auto doc = parse(res);
    EXPECT_EQ(str(doc, "id"), id);
    EXPECT_EQ(num(doc, "balance"), 200000);
    EXPECT_EQ(balanceOf(id), 200000);
}

TEST_F(HandlerTest, TopupRejectsNonPositiveAmount) {
    const auto id = createWallet();
    for (const auto *body : {R"({"amount":0})", R"({"amount":-100})"}) {
        const auto res = post("/wallets/" + id + "/topup", body);
        EXPECT_EQ(res.result(), http::status::unprocessable_entity) << body;
        EXPECT_EQ(str(parse(res), "error"), "amount must be positive");
    }
    EXPECT_EQ(balanceOf(id), 0);
}

TEST_F(HandlerTest, TopupRequiresIntegerAmount) {
    const auto id = createWallet();
    for (const auto *body :
         {R"({"amount":1.5})", R"({"amount":"100"})", R"({"amount":100.0})",
          R"({"amount":9223372036854775808})", R"({"amount":null})", "{}"}) {
        EXPECT_EQ(post("/wallets/" + id + "/topup", body).result(),
                  http::status::bad_request)
            << body;
    }
    EXPECT_EQ(balanceOf(id), 0);
}

TEST_F(HandlerTest, TopupUnknownWalletIsNotFound) {
    const auto res = post(std::string("/wallets/") + kUnknownId + "/topup",
                          R"({"amount":100})");
    EXPECT_EQ(res.result(), http::status::not_found);
}

TEST_F(HandlerTest, TopupOverflowIsConflict) {
    const auto id = funded(INT64_MAX);
    const auto res = post("/wallets/" + id + "/topup", R"({"amount":1})");
    EXPECT_EQ(res.result(), http::status::conflict);
    EXPECT_EQ(balanceOf(id), INT64_MAX);
}

TEST_F(HandlerTest, TransferMovesFunds) {
    const auto from = funded(100000);
    const auto to = funded(10000);
    const auto res = post("/transfers", transferBody(from, to, "30000"));
    EXPECT_EQ(res.result(), http::status::created);
    const auto doc = parse(res);
    EXPECT_EQ(str(doc, "id").size(), 36u);
    EXPECT_EQ(str(doc, "from"), from);
    EXPECT_EQ(str(doc, "to"), to);
    EXPECT_EQ(num(doc, "amount"), 30000);
    EXPECT_EQ(num(doc, "from_balance"), 70000);
    EXPECT_EQ(num(doc, "to_balance"), 40000);
    EXPECT_EQ(balanceOf(from), 70000);
    EXPECT_EQ(balanceOf(to), 40000);
}

TEST_F(HandlerTest, TransferWithInsufficientFundsIsConflict) {
    const auto from = funded(100);
    const auto to = createWallet();
    const auto res = post("/transfers", transferBody(from, to, "101"));
    EXPECT_EQ(res.result(), http::status::conflict);
    EXPECT_EQ(str(parse(res), "error"), "insufficient funds");
    EXPECT_EQ(balanceOf(from), 100);
    EXPECT_EQ(balanceOf(to), 0);
}

TEST_F(HandlerTest, TransferToSameWalletIsRejected) {
    const auto id = funded(100);
    const auto res = post("/transfers", transferBody(id, id, "1"));
    EXPECT_EQ(res.result(), http::status::unprocessable_entity);
    EXPECT_EQ(balanceOf(id), 100);
}

TEST_F(HandlerTest, TransferRejectsNonPositiveAmount) {
    const auto from = funded(100);
    const auto to = createWallet();
    for (const auto *amount : {"0", "-5"})
        EXPECT_EQ(post("/transfers", transferBody(from, to, amount)).result(),
                  http::status::unprocessable_entity)
            << amount;
    EXPECT_EQ(balanceOf(from), 100);
}

TEST_F(HandlerTest, TransferRequiresIntegerAmount) {
    const auto from = funded(100);
    const auto to = createWallet();
    for (const auto *amount : {"1.5", "\"10\"", "true"})
        EXPECT_EQ(post("/transfers", transferBody(from, to, amount)).result(),
                  http::status::bad_request)
            << amount;
}

TEST_F(HandlerTest, TransferWithUnknownWalletIsNotFound) {
    const auto id = funded(100);
    EXPECT_EQ(post("/transfers", transferBody(id, kUnknownId, "1")).result(),
              http::status::not_found);
    EXPECT_EQ(post("/transfers", transferBody(kUnknownId, id, "1")).result(),
              http::status::not_found);
    EXPECT_EQ(balanceOf(id), 100);
}

TEST_F(HandlerTest, TransferRequiresAllFields) {
    const auto from = funded(100);
    const auto to = createWallet();
    for (const auto &body :
         {R"({"to":")" + to + R"(","amount":1})",
          R"({"from":")" + from + R"(","amount":1})",
          R"({"from":")" + from + R"(","to":")" + to + R"("})",
          R"({"from":1,"to":")" + to + R"(","amount":1})"})
        EXPECT_EQ(post("/transfers", body).result(), http::status::bad_request)
            << body;
    EXPECT_EQ(balanceOf(from), 100);
}

TEST_F(HandlerTest, TransferWithSameIdempotencyKeyIsReplayed) {
    const auto from = funded(1000);
    const auto to = createWallet();
    const auto body = transferBody(from, to, "300");

    const auto first = transferWithKey(body, "key-1");
    const auto second = transferWithKey(body, "key-1");

    EXPECT_EQ(first.result(), http::status::created);
    EXPECT_EQ(second.result(), first.result());
    EXPECT_EQ(second.body(), first.body());
    EXPECT_EQ(balanceOf(from), 700);
    EXPECT_EQ(balanceOf(to), 300);
}

TEST_F(HandlerTest, IdempotencyKeyReusedForDifferentTransferIsRejected) {
    const auto from = funded(1000);
    const auto to = createWallet();
    transferWithKey(transferBody(from, to, "300"), "key-1");

    const auto res = transferWithKey(transferBody(from, to, "400"), "key-1");
    EXPECT_EQ(res.result(), http::status::unprocessable_entity);
    EXPECT_EQ(str(parse(res), "error"),
              "idempotency key was already used for a different transfer");
    EXPECT_EQ(balanceOf(from), 700);
}

TEST_F(HandlerTest, InvalidIdempotencyKeyIsBadRequest) {
    const auto from = funded(1000);
    const auto to = createWallet();
    for (const auto &key : {std::string(), std::string(256, 'k')})
        EXPECT_EQ(transferWithKey(transferBody(from, to, "300"), key).result(),
                  http::status::bad_request)
            << key.size();
    EXPECT_EQ(transferWithKey(transferBody(from, to, "300"),
                              std::string(255, 'k'))
                  .result(),
              http::status::created);
    EXPECT_EQ(balanceOf(from), 700);
}

TEST_F(HandlerTest, HistoryUsesDefaultPaging) {
    const auto id = createWallet();
    const auto res = call(http::verb::get, "/wallets/" + id + "/history", {}, "");
    EXPECT_EQ(res.result(), http::status::ok);
    const auto doc = parse(res);
    EXPECT_EQ(str(doc, "id"), id);
    EXPECT_EQ(num(doc, "limit"), 20);
    EXPECT_EQ(num(doc, "offset"), 0);
    ASSERT_TRUE(doc["items"].IsArray());
    EXPECT_EQ(doc["items"].Size(), 0u);
}

TEST_F(HandlerTest, HistoryReturnsEntries) {
    const auto from = funded(1000);
    const auto to = createWallet();
    const auto transferId =
        str(parse(post("/transfers", transferBody(from, to, "300"))), "id");

    const auto res =
        call(http::verb::get, "/wallets/" + from + "/history", {}, "");
    EXPECT_EQ(res.result(), http::status::ok);
    const auto doc = parse(res);
    const auto &items = doc["items"];
    ASSERT_EQ(items.Size(), 2u);

    EXPECT_STREQ(items[0]["kind"].GetString(), "transfer_out");
    EXPECT_EQ(items[0]["amount"].GetInt64(), -300);
    EXPECT_EQ(items[0]["balance_after"].GetInt64(), 700);
    EXPECT_EQ(items[0]["transfer_id"].GetString(), transferId);
    EXPECT_TRUE(items[0]["id"].IsInt64());
    EXPECT_TRUE(items[0]["created_at"].IsString());

    EXPECT_STREQ(items[1]["kind"].GetString(), "topup");
    EXPECT_EQ(items[1]["amount"].GetInt64(), 1000);
    EXPECT_TRUE(items[1]["transfer_id"].IsNull());
}

TEST_F(HandlerTest, HistoryAppliesLimitAndOffset) {
    const auto id = createWallet();
    for (const auto *amount : {"1", "2", "3", "4", "5"})
        post("/wallets/" + id + "/topup", std::string(R"({"amount":)") + amount + "}");

    const auto res = call(http::verb::get,
                          "/wallets/" + id + "/history?limit=2&offset=1", {}, "");
    EXPECT_EQ(res.result(), http::status::ok);
    const auto doc = parse(res);
    EXPECT_EQ(num(doc, "limit"), 2);
    EXPECT_EQ(num(doc, "offset"), 1);
    const auto &items = doc["items"];
    ASSERT_EQ(items.Size(), 2u);
    EXPECT_EQ(items[0]["amount"].GetInt64(), 4);
    EXPECT_EQ(items[1]["amount"].GetInt64(), 3);
}

TEST_F(HandlerTest, HistoryRejectsInvalidPaging) {
    const auto id = createWallet();
    for (const auto *query :
         {"limit=0", "limit=101", "limit=-1", "limit=abc", "limit=", "limit",
          "limit=1.5", "limit=+5", "offset=-1", "offset=abc", "offset=",
          "offset=99999999999999999999"}) {
        const auto res = call(http::verb::get,
                              "/wallets/" + id + "/history?" + query, {}, "");
        EXPECT_EQ(res.result(), http::status::bad_request) << query;
        EXPECT_TRUE(parse(res).HasMember("error")) << query;
    }
}

TEST_F(HandlerTest, HistoryAcceptsLimitBounds) {
    const auto id = createWallet();
    for (const auto *query : {"limit=1", "limit=100", "offset=0", "other=x"})
        EXPECT_EQ(call(http::verb::get, "/wallets/" + id + "/history?" + query,
                       {}, "")
                      .result(),
                  http::status::ok)
            << query;
}

TEST_F(HandlerTest, HistoryOfUnknownWalletIsNotFound) {
    for (const std::string id : {kUnknownId, "not-a-uuid"}) {
        const auto res =
            call(http::verb::get, "/wallets/" + id + "/history", {}, "");
        EXPECT_EQ(res.result(), http::status::not_found) << id;
    }
}
