#ifndef MINI_WALLET_TEST_DB_HPP
#define MINI_WALLET_TEST_DB_HPP

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

namespace mini_wallet::test {

inline constexpr const char *kUnreachableDb =
    "postgresql://nobody@127.0.0.1:1/none?connect_timeout=1";

inline std::string testDbUrl() {
    const char *url = std::getenv("MINI_WALLET_TEST_DB_URL");
    return url ? url : "";
}

class DbTest : public ::testing::Test {
  protected:
    void SetUp() override {
        url_ = testDbUrl();
        if (url_.empty())
            GTEST_SKIP() << "MINI_WALLET_TEST_DB_URL is not set";
    }

    const std::string &url() const { return url_; }

  private:
    std::string url_;
};

} // namespace mini_wallet::test

#endif
