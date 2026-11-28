#include "connection.hpp"

namespace mini_wallet::db {

namespace {

std::string trimmed(const char *message) {
    std::string text = message ? message : "";
    while (!text.empty() && (text.back() == '\n' || text.back() == ' '))
        text.pop_back();
    return text;
}

} // namespace

DbError::DbError(const std::string &message, std::string sqlState)
    : std::runtime_error(message), sqlState_(std::move(sqlState)) {}

Result::Result(PGresult *res) noexcept : res_(res, &PQclear) {}

int Result::rows() const noexcept { return PQntuples(res_.get()); }

bool Result::isNull(int row, int col) const noexcept {
    return PQgetisnull(res_.get(), row, col) != 0;
}

std::string_view Result::value(int row, int col) const noexcept {
    return {PQgetvalue(res_.get(), row, col),
            static_cast<std::size_t>(PQgetlength(res_.get(), row, col))};
}

long Result::affectedRows() const {
    const char *tuples = PQcmdTuples(res_.get());
    return tuples && *tuples ? std::stol(tuples) : 0;
}

Connection::Connection(const std::string &conninfo)
    : conn_(PQconnectdb(conninfo.c_str()), &PQfinish) {
    if (!conn_)
        throw DbError("out of memory allocating PGconn");
    if (PQstatus(conn_.get()) != CONNECTION_OK)
        throw DbError("connection failed: " +
                      trimmed(PQerrorMessage(conn_.get())));
}

Result Connection::exec(const char *sql,
                        const std::vector<std::string> &params) {
    std::vector<const char *> values;
    values.reserve(params.size());
    for (const auto &param : params)
        values.push_back(param.c_str());

    PGresult *raw =
        PQexecParams(conn_.get(), sql, static_cast<int>(values.size()),
                     nullptr, values.data(), nullptr, nullptr, 0);
    Result result(raw);

    const auto status = raw ? PQresultStatus(raw) : PGRES_FATAL_ERROR;
    if (status == PGRES_COMMAND_OK || status == PGRES_TUPLES_OK)
        return result;

    const char *state = raw ? PQresultErrorField(raw, PG_DIAG_SQLSTATE) : nullptr;
    throw DbError(trimmed(raw ? PQresultErrorMessage(raw)
                              : PQerrorMessage(conn_.get())),
                  state ? state : "");
}

bool Connection::healthy() const noexcept {
    return PQstatus(conn_.get()) == CONNECTION_OK;
}

bool Connection::idle() const noexcept {
    return PQtransactionStatus(conn_.get()) == PQTRANS_IDLE;
}

bool Connection::reset() noexcept {
    PQreset(conn_.get());
    return healthy();
}

} // namespace mini_wallet::db
