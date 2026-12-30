/*
 * SPDX-FileCopyrightText: 2026 David Brill
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <expected>
#include <optional>
#include <variant>

#include "constants.pb-c.h"
#include "esp_netif_ip_addr.h"
#include "esp_netif_types.h"
#include "intf_settings.pb-c.h"

namespace brilliant::ESPWifi {

  struct AutoSettings {};

  struct Ip4StaticSettings {
    esp_netif_ip_info_t netifInfo;
    esp_netif_dns_info_t primaryDns;
    std::optional<esp_netif_dns_info_t> secondaryDns;
  };

  struct Ip6StaticSettings {
    esp_netif_ip6_info_t netifInfo;
    esp_netif_dns_info_t primaryDns;
    std::optional<esp_netif_dns_info_t> secondaryDns;
  };

  using IntfSettings =
      std::variant<AutoSettings, Ip4StaticSettings, Ip6StaticSettings>;

  auto parseSettings(CmdSetIntfSettings* cmd)
      -> std::expected<IntfSettings, Status>;

}  // namespace brilliant::ESPWifi
