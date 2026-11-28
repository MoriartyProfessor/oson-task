#include "config.hpp"

#include <charconv>
#include <cstdlib>
#include <string_view>

namespace mini_wallet {

namespace {

std::optional<std::string_view> env(const char *name) {
    const char *value = std::getenv(name);
    if (!value || !*value)
        return std::nullopt;
    return std::string_view(value);
}

std::uint64_t envInt(const char *name, std::uint64_t fallback,
                     std::uint64_t min, std::uint64_t max) {
    const auto text = env(name);
    if (!text)
        return fallback;

    std::uint64_t value = 0;
    const auto end = text->data() + text->size();
    const auto [ptr, ec] = std::from_chars(text->data(), end, value);
    if (ec != std::errc{} || ptr != end || value < min || value > max)
        throw ConfigError(std::string(name) + " must be an integer between " +
                          std::to_string(min) + " and " +
                          std::to_string(max));
    return value;
}

spdlog::level::level_enum envLogLevel(const char *name,
                                      spdlog::level::level_enum fallback) {
    const auto text = env(name);
    if (!text)
        return fallback;

    const std::string value(*text);
    const auto level = spdlog::level::from_str(value);
    if (level == spdlog::level::off && value != "off")
        throw ConfigError(std::string(name) +
                          " must be one of trace, debug, info, warning, "
                          "error, critical, off");
    return level;
}

} // namespace

Config loadConfigFromEnv() {
    Config config;

    const auto dbUrl = env("MINI_WALLET_DB_URL");
    if (!dbUrl)
        throw ConfigError("MINI_WALLET_DB_URL is not set");
    config.dbUrl = std::string(*dbUrl);

    config.port = static_cast<std::uint16_t>(
        envInt("MINI_WALLET_PORT", config.port, 1, 65535));
    config.dbPoolSize =
        envInt("MINI_WALLET_DB_POOL_SIZE", config.dbPoolSize, 1, 1024);
    config.dbAcquireTimeout = std::chrono::milliseconds(
        envInt("MINI_WALLET_DB_ACQUIRE_TIMEOUT_MS",
               static_cast<std::uint64_t>(config.dbAcquireTimeout.count()), 1,
               600000));
    config.ioThreads =
        envInt("MINI_WALLET_IO_THREADS", config.ioThreads, 1, 256);
    config.logLevel = envLogLevel("MINI_WALLET_LOG_LEVEL", config.logLevel);
    if (const auto logFile = env("MINI_WALLET_LOG_FILE"))
        config.logFile = std::string(*logFile);

    return config;
}

} // namespace mini_wallet
