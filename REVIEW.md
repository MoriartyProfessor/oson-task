# Code Review

## Проблемы

Примерно от самых опасных к менее опасным.

1. Деньги хранятся в `double`. Числа IEEE 754 не умеют точно хранить десятичные дроби, поэтому при сложениях и вычитаниях копятся ошибки округления. Исправление: хранить суммы целымы числами (`std::int64_t`).

2. Не атомарные операции. Списание и зачисление идут двумя отдельными запросами. Если между ними произойдет какая-то ошибка или обрыв соединения, деньги спишутся у одного и не придут другому. Исправление: всё делать внутри одной транзакции `BEGIN ... COMMIT`, а при любой ошибке делать `ROLLBACK`.

3. Гонки. Сначала баланс читается, потом отдельно меняется. Два параллельных перевода могут оба прочитать старый баланс, оба пройти проверку и вместе увести баланс в минус. Исправление: блокировать строки через `SELECT ... FOR UPDATE` и проверять баланс прямо в `UPDATE` (`WHERE balance >= $2`).

4. SQL-инъекции. `from` и `to` ставятся прямо в текст запроса. Из-за этого злоумышленники могут провести SQL SQL-инъекции. Исправление: параметризованные запросы через `PQexecParams`.

5. Утечка `PGresult`. Результаты `PQexec` нигде не освобождаются, и из-за этого происходит утечка при каждой транзакции. Исправление: использовать `std::unique_ptr` с `PQclear` в качестве RAII удалителя.

6. Нет проверок ошибок после запросов. Статус запроса и число изменённых строк не проверяются. Функция может вернуть 0, хотя на саиои деле произошли ошибки. Исправление: проверять `PQresultStatus` и `PQcmdTuples` после каждого запроса.

8. Можно перевести самому себе. Исправление: добавить `from == to` проверку.

9. Не проверяются отрицательные суммы. Исправление: добавить `amount <= 0` проверку.

10. Чтение несуществующего кошелька. Если кошелька `from` нет, запрос вернёт 0 строк, а `PQgetvalue(r, 0, 0)` всё равно попытается прочитать первую строку. Тоже самое с `to`. Исправление: проверять статус и число строк (`PQntuples`) перед чтением.

11. Deadlock при встречных переводах. Если одновременно идут переводы A-B и B-A, и каждый блокирует сначала свой кошелёк, они будут ждать друг друга вечно. Исправление: всегда блокировать обе строки в одном порядке (`ORDER BY id`).

12. Состояние соединения не проверяется. Если вызывающий код уже открыл транзакцию на этом соединении, наш `BEGIN` не создаст новую, а наш `COMMIT` закоммитит и чужие изменения. Исправление: перед началом проверять `PQtransactionStatus` и отказываться работать, если соединение не свободно.

13. Неизвестный результат `COMMIT`. Если соединение оборвалось во время `COMMIT`, мы не знаем, прошёл перевод или нет. Повторять его вслепую опасно: можно списать деньги дважды. Исправление: отдельный статус `CommitUnknown`, чтобы вызывающий код проверил состояние, а не повторял перевод.

14. Коды ошибок — просто числа. -1 и 0 ничего не говорят о том, что случилось. Исправление: `enum class` со разными вариантами ошибок.

## Исправленная версия

```cpp
#include <libpq-fe.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

enum class [[nodiscard]] TransferStatus {
    Ok, InvalidAmount, SameAccount, AccountNotFound, InsufficientFunds,
    ConnectionNotReady, DbError, CommitUnknown
};

namespace {

using Result = std::unique_ptr<PGresult, decltype(&PQclear)>;

Result exec(PGconn* conn, const char* sql) {
    return {PQexec(conn, sql), &PQclear};
}

Result exec(PGconn* conn, const char* sql,
            const std::string& p1, const std::string& p2) {
    const char* params[] = {p1.c_str(), p2.c_str()};
    return {PQexecParams(conn, sql, 2, nullptr, params, nullptr, nullptr, 0),
            &PQclear};
}

bool succeeded(const Result& r, ExecStatusType expected = PGRES_COMMAND_OK) {
    return PQresultStatus(r.get()) == expected;
}

bool changedOneRow(const Result& r) {
    return std::string_view(PQcmdTuples(r.get())) == "1";
}

struct RollbackGuard {
    PGconn* conn;
    ~RollbackGuard() {
        if (PQtransactionStatus(conn) != PQTRANS_IDLE)
            exec(conn, "ROLLBACK");
    }
};

}

TransferStatus transfer(PGconn* conn, const std::string& from,
                        const std::string& to, std::int64_t amount) {
    if (amount <= 0) return TransferStatus::InvalidAmount;
    if (from == to) return TransferStatus::SameAccount;

    if (PQtransactionStatus(conn) != PQTRANS_IDLE)
        return TransferStatus::ConnectionNotReady;

    if (!succeeded(exec(conn, "BEGIN ISOLATION LEVEL READ COMMITTED")))
        return TransferStatus::DbError;
    RollbackGuard guard{conn};

    auto locked = exec(conn,
        "SELECT id FROM wallets WHERE id IN ($1, $2) ORDER BY id FOR UPDATE",
        from, to);
    if (!succeeded(locked, PGRES_TUPLES_OK)) return TransferStatus::DbError;
    if (PQntuples(locked.get()) != 2) return TransferStatus::AccountNotFound;

    const std::string value = std::to_string(amount);

    auto debit = exec(conn,
        "UPDATE wallets SET balance = balance - $2 "
        "WHERE id = $1 AND balance >= $2",
        from, value);
    if (!succeeded(debit)) return TransferStatus::DbError;
    if (!changedOneRow(debit)) return TransferStatus::InsufficientFunds;

    auto credit = exec(conn,
        "UPDATE wallets SET balance = balance + $2 WHERE id = $1",
        to, value);
    if (!succeeded(credit) || !changedOneRow(credit))
        return TransferStatus::DbError;

    if (!succeeded(exec(conn, "COMMIT")))
        return PQstatus(conn) == CONNECTION_OK ? TransferStatus::DbError
                                               : TransferStatus::CommitUnknown;
    return TransferStatus::Ok;
}
```
