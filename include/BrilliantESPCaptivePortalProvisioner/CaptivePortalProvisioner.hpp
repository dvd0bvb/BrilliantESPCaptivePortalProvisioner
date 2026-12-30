/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "BrilliantESPHttp/server/Server.hpp"
#include "BrilliantESPNetif/Netif.hpp"
#include "boost/capy/io_task.hpp"

namespace brilliant::ESPWifi {

  class Driver;
  class NetworkProvisioningManager;

  class CaptivePortalProvisioner {
  public:
    CaptivePortalProvisioner(ESPHttp::Server& server, ESPNetif::Netif& apNetif,
                             ESPNetif::Netif& staNetif);

    auto provision() -> boost::capy::io_task<>;

  private:
    auto tryStoredCredentials(Driver& driver) -> boost::capy::io_task<bool>;

    auto runProvisioner(NetworkProvisioningManager& manager)
        -> boost::capy::io_task<>;

    ESPHttp::Server& _server;

    ESPNetif::Netif& _apNetif;

    ESPNetif::Netif& _staNetif;
  };

}  // namespace brilliant::ESPWifi
