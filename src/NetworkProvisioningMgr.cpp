/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#include "NetworkProvisioningMgr.hpp"

#include <expected>
#include <system_error>
#include <utility>

#include "Error.hpp"
#include "network_provisioning/manager.h"
#include "network_provisioning/scheme_softap.h"

namespace brilliant::ESPWifi {

  NetworkProvisioningManager::~NetworkProvisioningManager() {
    if (_ownsMgr) {
      network_prov_mgr_deinit();
    }
    if (_externalHttpdHandleSet) {
      network_prov_scheme_softap_set_httpd_handle(nullptr);
    }
  }

  NetworkProvisioningManager::NetworkProvisioningManager(
      NetworkProvisioningManager&& other)
      : _ownsMgr(std::exchange(other._ownsMgr, false)),
        _externalHttpdHandle(other._externalHttpdHandle),
        _externalHttpdHandleSet(
            std::exchange(other._externalHttpdHandleSet, false)) {
    if (_externalHttpdHandleSet) {
      network_prov_scheme_softap_set_httpd_handle(&_externalHttpdHandle);
    }
  }

  auto NetworkProvisioningManager::operator=(NetworkProvisioningManager&& other)
      -> NetworkProvisioningManager& {
    if (this != &other) {
      if (_ownsMgr) {
        other._ownsMgr = false;
      } else {
        _ownsMgr = std::exchange(other._ownsMgr, false);
      }
      if (_externalHttpdHandleSet) {
        network_prov_scheme_softap_set_httpd_handle(nullptr);
      }
      _externalHttpdHandle = other._externalHttpdHandle;
      _externalHttpdHandleSet =
          std::exchange(other._externalHttpdHandleSet, false);
      if (_externalHttpdHandleSet) {
        network_prov_scheme_softap_set_httpd_handle(&_externalHttpdHandle);
      }
    }
    return *this;
  }

  auto NetworkProvisioningManager::create(
      const std::vector<std::string>& endpoints)
      -> std::expected<NetworkProvisioningManager, std::error_code> {
    network_prov_mgr_config_t provConfig{
        .scheme = network_prov_scheme_softap,
        .scheme_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE,
        .app_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE,
        .network_prov_wifi_conn_cfg = {.wifi_conn_attempts = 3},
        .mode = NETWORK_PROV_MODE_FULL};
    if (const auto ret = network_prov_mgr_init(provConfig); ret != ESP_OK) {
      return std::unexpected(make_error_code(NetworkProvErrc{ret}));
    }

    for (auto&& ep : endpoints) {
      if (const auto ret = network_prov_mgr_endpoint_create(ep.c_str());
          ret != ESP_OK) {
        network_prov_mgr_deinit();
        return std::unexpected(make_error_code(NetworkProvErrc{ret}));
      }
    }

    return NetworkProvisioningManager{};
  }

  auto NetworkProvisioningManager::isProvisioned() const
      -> std::expected<bool, std::error_code> {
    bool provisioned = false;
    if (const auto ret = network_prov_mgr_is_wifi_provisioned(&provisioned);
        ret != ESP_OK) {
      return std::unexpected(make_error_code(NetworkProvErrc{ret}));
    }
    return provisioned;
  }

  void NetworkProvisioningManager::useHttpServer(ESPHttp::Server& server) {
    _externalHttpdHandle = server.handle();
    _externalHttpdHandleSet = true;
    network_prov_scheme_softap_set_httpd_handle(&_externalHttpdHandle);
  }

  auto NetworkProvisioningManager::start(std::string_view apSsid,
                                         std::string_view apPassword)
      -> std::error_code {
    // no pop value, using AP pw as proof of physical possession seems
    // sufficient
    // TODO Kconfig should enable security 1
    return make_error_code(NetworkProvErrc{network_prov_mgr_start_provisioning(
        NETWORK_PROV_SECURITY_1, nullptr, apSsid.data(), apPassword.data())});
  }

  auto NetworkProvisioningManager::registerEndpoint(
      std::string_view name, protocomm_req_handler_t handler, void* context)
      -> std::error_code {
    return make_error_code(NetworkProvErrc{
        network_prov_mgr_endpoint_register(name.data(), handler, context)});
  }

  auto NetworkProvisioningManager::resetOnFailure() -> std::error_code {
    return make_error_code(
        NetworkProvErrc{network_prov_mgr_reset_wifi_sm_state_on_failure()});
  }

}  // namespace brilliant::ESPWifi
