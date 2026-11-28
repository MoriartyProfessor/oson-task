#ifndef MINI_WALLET_CONFIG_HPP
#define MINI_WALLET_CONFIG_HPP

#include <spdlog/common.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace mini_wallet {

class ConfigError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

struct Config {
    std::string dbUrl;
    std::uint16_t port = 8080;
    std::size_t dbPoolSize = 8;
    std::chrono::milliseconds dbAcquireTimeout{2000};
    std::size_t ioThreads = 1;
    spdlog::level::level_enum logLevel = spdlog::level::info;
    std::optional<std::string> logFile;
};

Config loadConfigFromEnv();

} // namespace mini_wallet

#endif
