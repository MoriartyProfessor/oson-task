#include "wallets.hpp"

#include <charconv>
#include <string_view>
#include <utility>

namespace mini_wallet::db {

namespace {

using Code = WalletError::Code;

constexpr std::string_view kInvalidTextRepresentation = "22P02";
constexpr std::string_view kNumericValueOutOfRange = "22003";
constexpr std::string_view kCheckViolation = "23514";

const char *describe(Code code) {
    switch (code) {
    case Code::NotFound:
        return "wallet not found";
    case Code::InvalidOwner:
        return "invalid owner";
    case Code::InvalidAmount:
        return "amount must be positive";
    case Code::SameWallet:
        return "cannot transfer to the same wallet";
    case Code::InsufficientFunds:
        return "insufficient funds";
    case Code::BalanceOverflow:
        return "balance would overflow";
    case Code::IdempotencyKeyReused:
        return "idempotency key was already used for a different transfer";
    }
    return "wallet error";
}

std::int64_t toInt64(std::string_view text) {
    std::int64_t value = 0;
    const auto end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end)
        throw DbError("unexpected integer from database: " + std::string(text));
    return value;
}

void requirePositive(std::int64_t amount) {
    if (amount <= 0)
        throw WalletError(Code::InvalidAmount);
}

template <typename Body> auto translated(Body &&body) {
    try {
        return body();
    } catch (const DbError &e) {
        if (e.sqlState() == kInvalidTextRepresentation)
            throw WalletError(Code::NotFound);
        if (e.sqlState() == kNumericValueOutOfRange)
            throw WalletError(Code::BalanceOverflow);
        throw;
    }
}

class Transaction {
  public:
    explicit Transaction(Connection &conn) : conn_(conn) { conn_.exec("BEGIN"); }

    ~Transaction() {
        if (committed_)
            return;
        try {
            conn_.exec("ROLLBACK");
        } catch (const DbError &) {
        }
    }

    Transaction(const Transaction &) = delete;
    Transaction &operator=(const Transaction &) = delete;

    void commit() {
        conn_.exec("COMMIT");
        committed_ = true;
    }

  private:
    Connection &conn_;
    bool committed_ = false;
};

Wallet walletFrom(const Result &result) {
    return {std::string(result.value(0, 0)), std::string(result.value(0, 1)),
            toInt64(result.value(0, 2))};
}

}

WalletError::WalletError(Code code)
    : std::runtime_error(describe(code)), code_(code) {}

Wallet WalletRepository::create(const std::string &owner) {
    auto conn = pool_.acquire();
    try {
        return walletFrom(conn->exec("INSERT INTO wallets (owner) VALUES ($1) "
                                     "RETURNING id, owner, balance",
                                     {owner}));
    } catch (const DbError &e) {
        if (e.sqlState() == kCheckViolation)
            throw WalletError(Code::InvalidOwner);
        throw;
    }
}

Wallet WalletRepository::find(const std::string &id) {
    return translated([&] {
        auto conn = pool_.acquire();
        const auto result = conn->exec(
            "SELECT id, owner, balance FROM wallets WHERE id = $1", {id});
        if (result.rows() == 0)
            throw WalletError(Code::NotFound);
        return walletFrom(result);
    });
}

std::int64_t WalletRepository::topup(const std::string &id,
                                     std::int64_t amount) {
    requirePositive(amount);
    return translated([&] {
        auto conn = pool_.acquire();
        const auto result = conn->exec(
            "WITH updated AS ("
            "  UPDATE wallets SET balance = balance + $2"
            "  WHERE id = $1 RETURNING id, balance)"
            " INSERT INTO history_book (wallet_id, kind, amount, balance_after)"
            " SELECT id, 'topup', $2, balance FROM updated"
            " RETURNING balance_after",
            {id, std::to_string(amount)});
        if (result.rows() == 0)
            throw WalletError(Code::NotFound);
        return toInt64(result.value(0, 0));
    });
}

Transfer WalletRepository::transfer(const std::string &from,
                                    const std::string &to,
                                    std::int64_t amount,
                                    const std::optional<std::string> &idempotencyKey) {
    requirePositive(amount);
    return translated([&] {
        auto conn = pool_.acquire();
        if (conn->exec("SELECT $1::uuid = $2::uuid", {from, to}).value(0, 0) ==
            "t")
            throw WalletError(Code::SameWallet);

        Transaction tx(*conn);
        const auto value = std::to_string(amount);
        const auto key = idempotencyKey.value_or("");

        if (idempotencyKey) {
            conn->exec("SELECT pg_advisory_xact_lock(hashtextextended($1, 0))",
                       {key});
            const auto previous = conn->exec(
                "SELECT t.id,"
                " t.from_wallet = $2::uuid AND t.to_wallet = $3::uuid"
                "   AND t.amount = $4::bigint,"
                " o.balance_after, i.balance_after"
                " FROM transfers t"
                " JOIN history_book o"
                "   ON o.transfer_id = t.id AND o.kind = 'transfer_out'"
                " JOIN history_book i"
                "   ON i.transfer_id = t.id AND i.kind = 'transfer_in'"
                " WHERE t.idempotency_key = $1",
                {key, from, to, value});
            if (previous.rows() != 0) {
                if (previous.value(0, 1) != "t")
                    throw WalletError(Code::IdempotencyKeyReused);
                return Transfer{std::string(previous.value(0, 0)),
                                toInt64(previous.value(0, 2)),
                                toInt64(previous.value(0, 3))};
            }
        }

        const auto locked =
            conn->exec("SELECT 1 FROM wallets WHERE id IN ($1, $2) "
                       "ORDER BY id FOR UPDATE",
                       {from, to});
        if (locked.rows() != 2)
            throw WalletError(Code::NotFound);

        const auto debit = conn->exec(
            "UPDATE wallets SET balance = balance - $2 "
            "WHERE id = $1 AND balance >= $2 RETURNING balance",
            {from, value});
        if (debit.rows() == 0)
            throw WalletError(Code::InsufficientFunds);

        const auto credit =
            conn->exec("UPDATE wallets SET balance = balance + $2 "
                       "WHERE id = $1 RETURNING balance",
                       {to, value});

        const std::string fromBalance(debit.value(0, 0));
        const std::string toBalance(credit.value(0, 0));
        const auto recorded = conn->exec(
            "WITH t AS ("
            "  INSERT INTO transfers"
            "    (from_wallet, to_wallet, amount, idempotency_key)"
            "  VALUES ($1, $2, $3, NULLIF($6, '')) RETURNING id)"
            " INSERT INTO history_book"
            "   (wallet_id, kind, amount, balance_after, transfer_id)"
            " SELECT $1::uuid, 'transfer_out', -$3::bigint, $4::bigint, id"
            " FROM t"
            " UNION ALL"
            " SELECT $2::uuid, 'transfer_in', $3::bigint, $5::bigint, id"
            " FROM t"
            " RETURNING transfer_id",
            {from, to, value, fromBalance, toBalance, key});

        tx.commit();
        return Transfer{std::string(recorded.value(0, 0)),
                        toInt64(fromBalance), toInt64(toBalance)};
    });
}

std::vector<HistoryEntry> WalletRepository::history(const std::string &id,
                                                    std::int64_t limit,
                                                    std::int64_t offset) {
    return translated([&] {
        auto conn = pool_.acquire();
        if (conn->exec("SELECT 1 FROM wallets WHERE id = $1", {id}).rows() == 0)
            throw WalletError(Code::NotFound);

        const auto result = conn->exec(
            "SELECT id, kind, amount, balance_after, transfer_id,"
            " to_char(created_at AT TIME ZONE 'UTC',"
            "         'YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"')"
            " FROM history_book WHERE wallet_id = $1"
            " ORDER BY id DESC LIMIT $2 OFFSET $3",
            {id, std::to_string(limit), std::to_string(offset)});

        std::vector<HistoryEntry> entries;
        entries.reserve(static_cast<std::size_t>(result.rows()));
        for (int row = 0; row < result.rows(); ++row) {
            std::optional<std::string> transferId;
            if (!result.isNull(row, 4))
                transferId.emplace(result.value(row, 4));
            entries.push_back({toInt64(result.value(row, 0)),
                               std::string(result.value(row, 1)),
                               toInt64(result.value(row, 2)),
                               toInt64(result.value(row, 3)),
                               std::move(transferId),
                               std::string(result.value(row, 5))});
        }
        return entries;
    });
}

}
