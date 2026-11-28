#include "db/wallets.hpp"
#include "test_db.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cctype>
#include <cstdint>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using mini_wallet::db::Connection;
using mini_wallet::db::ConnectionPool;
using mini_wallet::db::WalletError;
using mini_wallet::db::WalletRepository;
using mini_wallet::test::DbTest;
using Code = WalletError::Code;
using namespace std::chrono_literals;

namespace {

constexpr const char *kOwner = "998901234567";
constexpr const char *kUnknownId = "00000000-0000-0000-0000-000000000000";

template <typename Body> std::optional<Code> errorOf(Body &&body) {
    try {
        body();
    } catch (const WalletError &e) {
        return e.code();
    }
    return std::nullopt;
}

}

class WalletRepositoryTest : public DbTest {
  protected:
    void SetUp() override {
        DbTest::SetUp();
        if (IsSkipped())
            return;
        resetSchema();
        pool_ = std::make_unique<ConnectionPool>(url(), 8, 5s);
        wallets_ = std::make_unique<WalletRepository>(*pool_);
    }

    WalletRepository &wallets() { return *wallets_; }

    std::string scalar(const char *sql, const std::vector<std::string> &params = {}) {
        return std::string(Connection(url()).exec(sql, params).value(0, 0));
    }

    std::string funded(std::int64_t balance) {
        const auto id = wallets().create(kOwner).id;
        if (balance > 0)
            wallets().topup(id, balance);
        return id;
    }

  private:
    std::unique_ptr<ConnectionPool> pool_;
    std::unique_ptr<WalletRepository> wallets_;
};

TEST_F(WalletRepositoryTest, CreateReturnsEmptyWallet) {
    const auto wallet = wallets().create(kOwner);
    EXPECT_EQ(wallet.id.size(), 36u);
    EXPECT_EQ(wallet.owner, kOwner);
    EXPECT_EQ(wallet.balance, 0);
}

TEST_F(WalletRepositoryTest, CreateRejectsInvalidOwner) {
    EXPECT_EQ(errorOf([&] { wallets().create("12345"); }), Code::InvalidOwner);
    EXPECT_EQ(scalar("SELECT count(*) FROM wallets"), "0");
}

TEST_F(WalletRepositoryTest, FindReturnsStoredWallet) {
    const auto created = wallets().create(kOwner);
    const auto found = wallets().find(created.id);
    EXPECT_EQ(found.id, created.id);
    EXPECT_EQ(found.owner, kOwner);
    EXPECT_EQ(found.balance, 0);
}

TEST_F(WalletRepositoryTest, FindUnknownIsNotFound) {
    EXPECT_EQ(errorOf([&] { wallets().find(kUnknownId); }), Code::NotFound);
}

TEST_F(WalletRepositoryTest, FindMalformedIdIsNotFound) {
    EXPECT_EQ(errorOf([&] { wallets().find("not-a-uuid"); }), Code::NotFound);
}

TEST_F(WalletRepositoryTest, TopupAddsToBalanceAndRecordsHistory) {
    const auto id = wallets().create(kOwner).id;
    EXPECT_EQ(wallets().topup(id, 150000), 150000);
    EXPECT_EQ(wallets().topup(id, 50000), 200000);
    EXPECT_EQ(wallets().find(id).balance, 200000);
    EXPECT_EQ(scalar("SELECT count(*) FROM history_book "
                     "WHERE wallet_id = $1 AND kind = 'topup'",
                     {id}),
              "2");
    EXPECT_EQ(scalar("SELECT balance_after FROM history_book "
                     "WHERE wallet_id = $1 ORDER BY id DESC LIMIT 1",
                     {id}),
              "200000");
}

TEST_F(WalletRepositoryTest, TopupRejectsNonPositiveAmount) {
    const auto id = wallets().create(kOwner).id;
    EXPECT_EQ(errorOf([&] { wallets().topup(id, 0); }), Code::InvalidAmount);
    EXPECT_EQ(errorOf([&] { wallets().topup(id, -1); }), Code::InvalidAmount);
    EXPECT_EQ(wallets().find(id).balance, 0);
}

TEST_F(WalletRepositoryTest, TopupUnknownIsNotFound) {
    EXPECT_EQ(errorOf([&] { wallets().topup(kUnknownId, 1); }), Code::NotFound);
    EXPECT_EQ(errorOf([&] { wallets().topup("bad", 1); }), Code::NotFound);
}

TEST_F(WalletRepositoryTest, TopupOverflowIsRejected) {
    const auto id = funded(INT64_MAX);
    EXPECT_EQ(errorOf([&] { wallets().topup(id, 1); }), Code::BalanceOverflow);
    EXPECT_EQ(wallets().find(id).balance, INT64_MAX);
}

TEST_F(WalletRepositoryTest, TransferMovesFundsAndRecordsIt) {
    const auto from = funded(100000);
    const auto to = funded(10000);

    const auto transfer = wallets().transfer(from, to, 30000);
    EXPECT_EQ(transfer.fromBalance, 70000);
    EXPECT_EQ(transfer.toBalance, 40000);
    EXPECT_EQ(wallets().find(from).balance, 70000);
    EXPECT_EQ(wallets().find(to).balance, 40000);

    EXPECT_EQ(scalar("SELECT count(*) FROM transfers WHERE id = $1 "
                     "AND from_wallet = $2 AND to_wallet = $3 AND amount = 30000",
                     {transfer.id, from, to}),
              "1");
    EXPECT_EQ(scalar("SELECT amount || ':' || balance_after FROM history_book "
                     "WHERE transfer_id = $1 AND wallet_id = $2 "
                     "AND kind = 'transfer_out'",
                     {transfer.id, from}),
              "-30000:70000");
    EXPECT_EQ(scalar("SELECT amount || ':' || balance_after FROM history_book "
                     "WHERE transfer_id = $1 AND wallet_id = $2 "
                     "AND kind = 'transfer_in'",
                     {transfer.id, to}),
              "30000:40000");
}

TEST_F(WalletRepositoryTest, TransferOfWholeBalanceLeavesZero) {
    const auto from = funded(500);
    const auto to = funded(0);
    EXPECT_EQ(wallets().transfer(from, to, 500).fromBalance, 0);
}

TEST_F(WalletRepositoryTest, TransferWithInsufficientFundsChangesNothing) {
    const auto from = funded(100);
    const auto to = funded(0);
    EXPECT_EQ(errorOf([&] { wallets().transfer(from, to, 101); }),
              Code::InsufficientFunds);
    EXPECT_EQ(wallets().find(from).balance, 100);
    EXPECT_EQ(wallets().find(to).balance, 0);
    EXPECT_EQ(scalar("SELECT count(*) FROM transfers"), "0");
}

TEST_F(WalletRepositoryTest, TransferToSameWalletIsRejected) {
    const auto id = funded(100);
    std::string upper = id;
    for (auto &c : upper)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    EXPECT_EQ(errorOf([&] { wallets().transfer(id, id, 1); }), Code::SameWallet);
    EXPECT_EQ(errorOf([&] { wallets().transfer(id, upper, 1); }),
              Code::SameWallet);
    EXPECT_EQ(wallets().find(id).balance, 100);
}

TEST_F(WalletRepositoryTest, TransferWithUnknownWalletIsNotFound) {
    const auto id = funded(100);
    EXPECT_EQ(errorOf([&] { wallets().transfer(id, kUnknownId, 1); }),
              Code::NotFound);
    EXPECT_EQ(errorOf([&] { wallets().transfer(kUnknownId, id, 1); }),
              Code::NotFound);
    EXPECT_EQ(errorOf([&] { wallets().transfer(id, "bad", 1); }),
              Code::NotFound);
    EXPECT_EQ(wallets().find(id).balance, 100);
}

TEST_F(WalletRepositoryTest, TransferRejectsNonPositiveAmount) {
    const auto from = funded(100);
    const auto to = funded(0);
    EXPECT_EQ(errorOf([&] { wallets().transfer(from, to, 0); }),
              Code::InvalidAmount);
    EXPECT_EQ(errorOf([&] { wallets().transfer(from, to, -5); }),
              Code::InvalidAmount);
}

TEST_F(WalletRepositoryTest, TransferOverflowIsRejectedAndRolledBack) {
    const auto from = funded(10);
    const auto to = funded(INT64_MAX);
    EXPECT_EQ(errorOf([&] { wallets().transfer(from, to, 1); }),
              Code::BalanceOverflow);
    EXPECT_EQ(wallets().find(from).balance, 10);
    EXPECT_EQ(scalar("SELECT count(*) FROM transfers"), "0");
}

TEST_F(WalletRepositoryTest, RepeatedIdempotencyKeyTransfersOnce) {
    const auto from = funded(1000);
    const auto to = funded(0);

    const auto first = wallets().transfer(from, to, 300, "key-1");
    wallets().topup(from, 50);
    const auto second = wallets().transfer(from, to, 300, "key-1");

    EXPECT_EQ(second.id, first.id);
    EXPECT_EQ(second.fromBalance, 700);
    EXPECT_EQ(second.toBalance, 300);
    EXPECT_EQ(wallets().find(from).balance, 750);
    EXPECT_EQ(wallets().find(to).balance, 300);
    EXPECT_EQ(scalar("SELECT count(*) FROM transfers"), "1");
    EXPECT_EQ(scalar("SELECT idempotency_key FROM transfers WHERE id = $1",
                     {first.id}),
              "key-1");
}

TEST_F(WalletRepositoryTest, IdempotencyKeyReusedForDifferentTransferIsRejected) {
    const auto from = funded(1000);
    const auto to = funded(0);
    const auto other = funded(0);
    wallets().transfer(from, to, 300, "key-1");

    EXPECT_EQ(errorOf([&] { wallets().transfer(from, to, 301, "key-1"); }),
              Code::IdempotencyKeyReused);
    EXPECT_EQ(errorOf([&] { wallets().transfer(from, other, 300, "key-1"); }),
              Code::IdempotencyKeyReused);
    EXPECT_EQ(errorOf([&] { wallets().transfer(to, from, 300, "key-1"); }),
              Code::IdempotencyKeyReused);
    EXPECT_EQ(wallets().find(from).balance, 700);
    EXPECT_EQ(scalar("SELECT count(*) FROM transfers"), "1");
}

TEST_F(WalletRepositoryTest, FailedTransferDoesNotConsumeIdempotencyKey) {
    const auto from = funded(100);
    const auto to = funded(0);

    EXPECT_EQ(errorOf([&] { wallets().transfer(from, to, 300, "key-1"); }),
              Code::InsufficientFunds);
    wallets().topup(from, 200);

    EXPECT_EQ(wallets().transfer(from, to, 300, "key-1").fromBalance, 0);
    EXPECT_EQ(wallets().find(to).balance, 300);
}

TEST_F(WalletRepositoryTest, DistinctIdempotencyKeysTransferIndependently) {
    const auto from = funded(1000);
    const auto to = funded(0);
    const auto first = wallets().transfer(from, to, 300, "key-1");
    const auto second = wallets().transfer(from, to, 300, "key-2");
    EXPECT_NE(first.id, second.id);
    EXPECT_EQ(wallets().find(from).balance, 400);
}

TEST_F(WalletRepositoryTest, TransfersWithoutIdempotencyKeyAreNotDeduplicated) {
    const auto from = funded(1000);
    const auto to = funded(0);
    wallets().transfer(from, to, 300);
    wallets().transfer(from, to, 300);
    EXPECT_EQ(wallets().find(from).balance, 400);
    EXPECT_EQ(scalar("SELECT count(*) FROM transfers "
                     "WHERE idempotency_key IS NULL"),
              "2");
}

TEST_F(WalletRepositoryTest, ConcurrentRequestsWithSameIdempotencyKeyTransferOnce) {
    constexpr int kThreads = 8;
    const auto from = funded(1000);
    const auto to = funded(0);

    std::vector<std::string> ids(kThreads);
    std::atomic<int> unexpected{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t] {
            try {
                ids[t] = wallets().transfer(from, to, 300, "key-1").id;
            } catch (...) {
                ++unexpected;
            }
        });
    }
    for (auto &thread : threads)
        thread.join();

    EXPECT_EQ(unexpected, 0);
    for (const auto &id : ids)
        EXPECT_EQ(id, ids.front());
    EXPECT_EQ(wallets().find(from).balance, 700);
    EXPECT_EQ(wallets().find(to).balance, 300);
    EXPECT_EQ(scalar("SELECT count(*) FROM transfers"), "1");
}

TEST_F(WalletRepositoryTest, ConcurrentOppositeTransfersPreserveTotal) {
    constexpr int kThreads = 8;
    constexpr int kIterations = 50;
    const auto a = funded(1000);
    const auto b = funded(1000);

    std::atomic<int> succeeded{0};
    std::atomic<int> unexpected{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < kIterations; ++i) {
                const bool forward = (t + i) % 2 == 0;
                try {
                    wallets().transfer(forward ? a : b, forward ? b : a, 7);
                    ++succeeded;
                } catch (const WalletError &e) {
                    if (e.code() != Code::InsufficientFunds)
                        ++unexpected;
                } catch (...) {
                    ++unexpected;
                }
            }
        });
    }
    for (auto &thread : threads)
        thread.join();

    EXPECT_EQ(unexpected, 0);
    EXPECT_EQ(wallets().find(a).balance + wallets().find(b).balance, 2000);
    EXPECT_EQ(scalar("SELECT count(*) FROM transfers"),
              std::to_string(succeeded.load()));
    for (const auto &id : {a, b})
        EXPECT_EQ(scalar("SELECT sum(amount) FROM history_book "
                         "WHERE wallet_id = $1",
                         {id}),
                  std::to_string(wallets().find(id).balance));
}

TEST_F(WalletRepositoryTest, HistoryOfNewWalletIsEmpty) {
    EXPECT_TRUE(wallets().history(funded(0), 20, 0).empty());
}

TEST_F(WalletRepositoryTest, HistoryListsOperationsNewestFirst) {
    const auto a = funded(1000);
    const auto b = funded(0);
    const auto transfer = wallets().transfer(a, b, 300);

    const auto entries = wallets().history(a, 20, 0);
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].kind, "transfer_out");
    EXPECT_EQ(entries[0].amount, -300);
    EXPECT_EQ(entries[0].balanceAfter, 700);
    EXPECT_EQ(entries[0].transferId, transfer.id);
    EXPECT_EQ(entries[1].kind, "topup");
    EXPECT_EQ(entries[1].amount, 1000);
    EXPECT_EQ(entries[1].balanceAfter, 1000);
    EXPECT_FALSE(entries[1].transferId.has_value());
    EXPECT_GT(entries[0].id, entries[1].id);

    const auto incoming = wallets().history(b, 20, 0);
    ASSERT_EQ(incoming.size(), 1u);
    EXPECT_EQ(incoming[0].kind, "transfer_in");
    EXPECT_EQ(incoming[0].amount, 300);
    EXPECT_EQ(incoming[0].transferId, transfer.id);
}

TEST_F(WalletRepositoryTest, HistoryPagesWithLimitAndOffset) {
    const auto id = funded(0);
    for (int amount = 1; amount <= 5; ++amount)
        wallets().topup(id, amount);

    const auto page = wallets().history(id, 2, 1);
    ASSERT_EQ(page.size(), 2u);
    EXPECT_EQ(page[0].amount, 4);
    EXPECT_EQ(page[1].amount, 3);
    EXPECT_TRUE(wallets().history(id, 2, 5).empty());
}

TEST_F(WalletRepositoryTest, HistoryTimestampIsUtcIso8601) {
    const auto id = funded(10);
    const auto createdAt = wallets().history(id, 1, 0).at(0).createdAt;
    EXPECT_EQ(createdAt.size(), 27u) << createdAt;
    EXPECT_EQ(createdAt[10], 'T');
    EXPECT_EQ(createdAt.back(), 'Z');
}

TEST_F(WalletRepositoryTest, HistoryOfUnknownWalletIsNotFound) {
    EXPECT_EQ(errorOf([&] { wallets().history(kUnknownId, 20, 0); }),
              Code::NotFound);
    EXPECT_EQ(errorOf([&] { wallets().history("bad", 20, 0); }),
              Code::NotFound);
}
