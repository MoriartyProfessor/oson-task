#ifndef MINI_WALLET_HANDLERS_HPP
#define MINI_WALLET_HANDLERS_HPP

#include "db/wallets.hpp"
#include "router.hpp"

namespace mini_wallet {

void addWalletRoutes(Router &router, db::WalletRepository &wallets);

}

#endif
