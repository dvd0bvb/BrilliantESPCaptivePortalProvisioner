/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <expected>
#include <string>
#include <system_error>
#include <vector>

#include "BrilliantESPHttp/server/Server.hpp"
#include "protocomm.h"

namespace brilliant::ESPWifi {

  class NetworkProvisioningManager {
  public:
    ~NetworkProvisioningManager();

    NetworkProvisioningManager(const NetworkProvisioningManager&) = delete;

    auto operator=(const NetworkProvisioningManager&)
        -> NetworkProvisioningManager& = delete;

    NetworkProvisioningManager(NetworkProvisioningManager&& other);

    auto operator=(NetworkProvisioningManager&& other)
        -> NetworkProvisioningManager&;

    static auto create(const std::vector<std::string>& endpoints)
        -> std::expected<NetworkProvisioningManager, std::error_code>;

    auto isProvisioned() const -> std::expected<bool, std::error_code>;

    void useHttpServer(ESPHttp::Server& server);

    auto start(std::string_view apSsid, std::string_view apPassword)
        -> std::error_code;

    auto registerEndpoint(std::string_view name,
                          protocomm_req_handler_t handler, void* context)
        -> std::error_code;

    auto resetOnFailure() -> std::error_code;

  private:
    NetworkProvisioningManager() = default;

    bool _ownsMgr{false};
    httpd_handle_t _externalHttpdHandle{nullptr};
    bool _externalHttpdHandleSet{false};
  };

}  // namespace brilliant::ESPWifi