#ifndef MINI_WALLET_DB_WALLETS_HPP
#define MINI_WALLET_DB_WALLETS_HPP

#include "pool.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>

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

class WalletRepository {
  public:
    explicit WalletRepository(ConnectionPool &pool) noexcept : pool_(pool) {}

    Wallet create(const std::string &owner);
    Wallet find(const std::string &id);
    std::int64_t topup(const std::string &id, std::int64_t amount);
    Transfer transfer(const std::string &from, const std::string &to,
                      std::int64_t amount);

  private:
    ConnectionPool &pool_;
};

}

#endif
