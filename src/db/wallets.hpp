#ifndef MINI_WALLET_DB_WALLETS_HPP
#define MINI_WALLET_DB_WALLETS_HPP

#include "pool.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace mini_wallet::db {

class WalletError : public std::runtime_error {
  public:
    enum class Code {
        NotFound,
        InvalidOwner,
        InvalidAmount,
        SameWallet,
        InsufficientFunds,
        BalanceOverflow,
        IdempotencyKeyReused,
    };

    explicit WalletError(Code code);

    Code code() const noexcept { return code_; }

  private:
    Code code_;
};

struct Wallet {
    std::string id;
    std::string owner;
    std::int64_t balance;
};

struct Transfer {
    std::string id;
    std::int64_t fromBalance;
    std::int64_t toBalance;
};

struct HistoryEntry {
    std::int64_t id;
    std::string kind;
    std::int64_t amount;
    std::int64_t balanceAfter;
    std::optional<std::string> transferId;
    std::string createdAt;
};

class WalletRepository {
  public:
    explicit WalletRepository(ConnectionPool &pool) noexcept : pool_(pool) {}

    Wallet create(const std::string &owner);
    Wallet find(const std::string &id);
    std::int64_t topup(const std::string &id, std::int64_t amount);
    Transfer transfer(const std::string &from, const std::string &to,
                      std::int64_t amount,
                      const std::optional<std::string> &idempotencyKey = {});
    std::vector<HistoryEntry> history(const std::string &id,
                                      std::int64_t limit, std::int64_t offset);

  private:
    ConnectionPool &pool_;
};

}

#endif
